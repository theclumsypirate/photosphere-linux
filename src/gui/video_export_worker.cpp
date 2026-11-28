#include "gui/video_export_worker.hpp"

#include "core/stitcher.hpp"
#include "core/stabilize.hpp"
#include "io/insv_reader.hpp"
#include "io/insv_telemetry.hpp"
#include "io/video_writer.hpp"

#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

namespace ps::gui {

VideoExportWorker::VideoExportWorker(QObject* parent) : QObject(parent) {}

void VideoExportWorker::setOptions(const Options& options) { options_ = options; }

void VideoExportWorker::setCancelFlag(std::atomic<bool>* flag) { cancelFlag_ = flag; }

void VideoExportWorker::run() {
    auto cancelled = [this]() { return cancelFlag_ && cancelFlag_->load(); };
    int width = options_.width;
    if (width & 1) --width;
    if (width < 256) width = 256;

    StitchOptions stitchOptions;
    stitchOptions.width = width;
    stitchOptions.fisheyeFovDegrees = options_.fisheyeFovDegrees;
    stitchOptions.multiband = options_.multiband;
    stitchOptions.flipLenses = options_.flipLenses;
    stitchOptions.dropOutliers = false;
    stitchOptions.useLocalWarp = false;
    stitchOptions.useSeams = false;

    std::string error;
    const double duration = io::insvDuration(options_.input);
    const double end = options_.endTime > 0
                           ? std::min(options_.endTime, duration)
                           : duration;
    std::vector<double> times;
    for (double t = options_.startTime; t < end; t += options_.everySeconds)
        times.push_back(t);
    if (times.empty()) times.push_back(options_.startTime);

    Stabilizer stabilizer;
    bool stabilized = false;
    if (options_.horizonLock || options_.flowState || options_.rotateAudio) {
        io::InsvTelemetry telemetry;
        std::string telemetryError;
        if (!io::readInsvTelemetry(options_.input, telemetry, telemetryError)) {
            emit progress(0, static_cast<int>(times.size()),
                          QString("IMU unavailable: ") + QString::fromStdString(telemetryError));
        } else {
            StabilizeOptions stabilizeOptions;
            stabilizeOptions.mode = options_.flowState ? StabilizeMode::FlowState
                                                       : StabilizeMode::HorizonLock;
            stabilizeOptions.smoothSeconds = options_.smoothSeconds;
            stabilized = stabilizer.load(telemetry, stabilizeOptions, telemetryError);
        }
    }

    io::Mp4Writer writer(options_.output, width, width / 2, options_.fps);
    writer.setVideoQuality(18.0, 0);
    writer.setHevc(options_.hevc);
    writer.setSphericalMetadata(options_.spherical);
    if (options_.rotateAudio && stabilizer.valid())
        writer.setAmbisonicRotation([&stabilizer](double t) {
            return stabilizer.orientationAt(t);
        });
    const double videoEnd = options_.startTime +
                            static_cast<double>(times.size()) * options_.everySeconds;
    writer.setAudioSource(options_.input, options_.startTime,
                          options_.endTime > 0 ? std::min(options_.endTime, videoEnd)
                                               : videoEnd);
    if (!writer.open(error)) {
        emit finished(false, QString::fromStdString(error));
        return;
    }
    emit progress(0, static_cast<int>(times.size()), "Decoding video frames...");

    int written = 0;
    bool writeFailed = false;
    const size_t total = times.size();
    auto onFrames = [&](const std::vector<LensFrame>& frames) -> bool {
        if (cancelled()) return false;
        if (frames.empty()) return true;
        // Never emit more frames than the selected range requested. A decoder
        // may deliver a frame past the last timestamp because of keyframe
        // alignment, and writing it would inflate the progress counter.
        if (written >= static_cast<int>(total)) return false;
        if (frames[0].lens == -1) {
            cv::Mat direct = frames[0].image;
            if (direct.cols != width || direct.rows != width / 2)
                cv::resize(direct, direct, cv::Size(width, width / 2),
                           0, 0, cv::INTER_AREA);
            if (!writer.write(direct, error)) { writeFailed = true; return false; }
            ++written;
            return true;
        }
        if (frames.size() < 2 || frames[0].lens == frames[1].lens) return true;
        std::string diagnostics;
        const Panorama pano = stitchDualFisheye({frames[0], frames[1]},
                                                stitchOptions, diagnostics);
        if (pano.equirect.empty()) return true;
        cv::Mat frame = pano.equirect;
        // Both the decoder timestamp and the IMU timeline are relative to the
        // start of the source video, not to the selected export range.
        if (stabilized) frame = stabilizer.apply(frame, frames[0].timestamp);
        if (frame.empty()) return true;
        if (!writer.write(frame, error)) { writeFailed = true; return false; }
        ++written;
        emit progress(written, static_cast<int>(total),
                          QString("Encoding frame %1 of %2").arg(written).arg(total));
        return true;
    };
    const bool decodeOk = io::streamInsvAtTimes(options_.input, times, onFrames, error);
    std::string finishError;
    const bool muxOk = writer.finish(finishError);
    if (!finishError.empty() && error.empty()) error = finishError;
    if (cancelled()) {
        emit finished(false, "Export cancelled");
    } else if (!decodeOk || writeFailed || !muxOk || !error.empty() || written == 0) {
        emit finished(false, error.empty()
                                 ? "Video export failed"
                                 : QString::fromStdString(error));
    } else {
        emit finished(true, QString("Exported %1 panorama frames to %2")
                                .arg(written)
                                .arg(QString::fromStdString(options_.output)));
    }
}

} // namespace ps::gui
