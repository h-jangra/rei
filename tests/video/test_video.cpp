// Tests of the small pieces of Videos (src/video/util.h) and shared segment/ffmpeg helpers (src/tools/video_ops.inc).
#include <cstdio>
#include <cstdlib>
#include <map>
#include <sstream>

#include "../../src/video/util.h"
#include "../../src/tools/video_ops.inc"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)

static bool hasArg(const std::vector<std::string>& a, const std::string& want) {
    return std::find(a.begin(), a.end(), want) != a.end();
}
static std::string joinArgs(const std::vector<std::string>& a) {
    std::string out;
    for (const auto& s : a) { if (!out.empty()) out += ' '; out += s; }
    return out;
}

int main() {
    CHECK(vid::formatTime(0) == "0:00");
    CHECK(vid::formatTime(65) == "1:05");
    CHECK(vid::formatTime(3723.9) == "1:02:03");
    CHECK(vid::formatTime(-4) == "0:00");
    CHECK(vid::formatTime(NAN) == "0:00");
    CHECK(vid::nextSpeed(1.0) == 1.25);
    CHECK(vid::nextSpeed(2.0) == 0.5);
    CHECK(vid::nextSpeed(3.3) == 1.0);
    CHECK(vid::speedLabel(1.0) == "1×");
    CHECK(vid::speedLabel(1.5) == "1.5×");
    CHECK(vid::speedLabel(0.75) == "0.75×");
    CHECK(vid::barFraction(50, 0, 100) == 0.5);
    CHECK(vid::barFraction(-10, 0, 100) == 0);
    CHECK(vid::barFraction(500, 0, 100) == 1);
    CHECK(vid::barFraction(5, 0, 0) == 0);

    // Segment editing operations
    std::vector<vid::Segment> segs = {{0.0, 10.0}};
    CHECK(vid::isFullSingle(segs, 10.0));
    CHECK(std::fabs(vid::totalDuration(segs) - 10.0) < 1e-6);

    // Reject splits too close to edge
    CHECK(vid::splitSegmentAt(segs, 0.05) == -1);
    CHECK(vid::splitSegmentAt(segs, 9.95) == -1);
    CHECK(segs.size() == 1);

    // Valid split -> 2 segments
    CHECK(vid::splitSegmentAt(segs, 4.0) == 1);
    CHECK(segs.size() == 2);
    CHECK(segs[0].start == 0.0 && segs[0].end == 4.0);
    CHECK(segs[1].start == 4.0 && segs[1].end == 10.0);
    CHECK(std::fabs(segs[1].pos - 4.0) < 1e-6);
    CHECK(!vid::isFullSingle(segs, 10.0));

    // Split second segment -> 3 segments, then rearrange and remove
    CHECK(vid::splitSegmentAt(segs, 7.0, 1) == 2);
    CHECK(segs.size() == 3);
    CHECK(std::fabs(segs[2].pos - 7.0) < 1e-6);
    CHECK(vid::moveSegment(segs, 2, 0));
    CHECK(segs[0].start == 7.0 && segs[0].end == 10.0);
    CHECK(segs[1].start == 0.0 && segs[1].end == 4.0);
    CHECK(segs[2].start == 4.0 && segs[2].end == 7.0);
    CHECK(!vid::moveSegment(segs, -1, 0));
    CHECK(!vid::moveSegment(segs, 0, 3));

    CHECK(vid::removeSegment(segs, 1));
    CHECK(segs.size() == 2);
    CHECK(std::fabs(vid::totalDuration(segs) - 6.0) < 1e-6);

    // Resize respects minimum length and video bounds
    CHECK(vid::resizeSegment(segs, 0, true, 9.99, 10.0));
    CHECK(std::fabs(segs[0].start - 9.9) < 1e-6);
    CHECK(vid::resizeSegment(segs, 0, false, 15.0, 10.0));
    CHECK(std::fabs(segs[0].end - 10.0) < 1e-6);

    // Cannot remove the last remaining segment
    CHECK(vid::removeSegment(segs, 0));
    CHECK(!vid::removeSegment(segs, 0));
    CHECK(segs.size() == 1);

    // Output-time <-> source-time mapping across deleted middle clip and reordered clips
    const std::vector<vid::Segment> gapless = {{0.0, 2.0}, {3.5, 6.0}};
    CHECK(std::fabs(vid::outputPosFor(gapless, 0, 1.25) - 1.25) < 1e-6);
    CHECK(std::fabs(vid::outputPosFor(gapless, 1, 3.5) - 2.0) < 1e-6);
    CHECK(std::fabs(vid::outputPosFor(gapless, 1, 5.0) - 3.5) < 1e-6);
    int si = -1; double sp = 0;
    CHECK(vid::sourcePosFor(gapless, 1.5, si, sp) && si == 0 && std::fabs(sp - 1.5) < 1e-6);
    CHECK(vid::sourcePosFor(gapless, 2.5, si, sp) && si == 1 && std::fabs(sp - 4.0) < 1e-6);
    CHECK(vid::sourcePosFor(gapless, 99.0, si, sp) && si == 1 && std::fabs(sp - 6.0) < 1e-6);
    const std::vector<vid::Segment> reordered = {{6.0, 8.0}, {1.0, 3.0}};
    CHECK(vid::sourcePosFor(reordered, 0.5, si, sp) && si == 0 && std::fabs(sp - 6.5) < 1e-6);
    CHECK(vid::sourcePosFor(reordered, 2.5, si, sp) && si == 1 && std::fabs(sp - 1.5) < 1e-6);
    CHECK(std::fabs(vid::outputPosFor(reordered, 1, 2.0) - 3.0) < 1e-6);

    // FFmpeg command generation
    vid::Info info;
    info.dur = 10.0; info.w = 1280; info.h = 720; info.video = true; info.audio = true; info.vcodec = "h264"; info.acodec = "aac";
    int selTrimCopy[2] = {1, 0};
    CHECK(vid::ffmpegSegmentsArgs(vid::kTrim, selTrimCopy, info, "in.mp4", "out.mp4", {}).empty());
    const auto fullCopy = vid::ffmpegSegmentsArgs(vid::kTrim, selTrimCopy, info, "in.mp4", "out.mp4", {{0.0, 10.0}});
    CHECK(hasArg(fullCopy, "copy") && !hasArg(fullCopy, "-filter_complex"));

    const std::vector<vid::Segment> two = {{6.0, 8.0}, {1.0, 3.0}};
    CHECK(vid::exportNeedsReencode(vid::kTrim, selTrimCopy, two));
    const auto multiTrim = joinArgs(vid::ffmpegSegmentsArgs(vid::kTrim, selTrimCopy, info, "in.mp4", "out.mp4", two));
    CHECK(multiTrim.find("-filter_complex") != std::string::npos);
    CHECK(multiTrim.find("[0:v:0]trim=start=") != std::string::npos);
    CHECK(multiTrim.find("[0:a:0]atrim=start=") != std::string::npos);
    CHECK(multiTrim.find("aresample=async=1:first_pts=0") != std::string::npos);
    CHECK(multiTrim.find("concat=n=2:v=1:a=1[vout][aout]") != std::string::npos);
    CHECK(multiTrim.find("libx264") != std::string::npos);

    int selTrimExact[2] = {0, 0};
    const auto singleExact = joinArgs(vid::ffmpegSegmentsArgs(vid::kTrim, selTrimExact, info, "in.mp4", "out.mp4", {{1.0, 4.0}}));
    CHECK(singleExact.find("aresample=async=1:first_pts=0") != std::string::npos);

    int selGif[2] = {1, 0};
    const auto multiGif = joinArgs(vid::ffmpegSegmentsArgs(vid::kGif, selGif, info, "in.mp4", "out.gif", two));
    CHECK(multiGif.find("concat=n=2:v=1:a=0[vout]") != std::string::npos);
    CHECK(multiGif.find("palettegen") != std::string::npos);
    CHECK(multiGif.find("-map [gout]") != std::string::npos);

    int selComp[2] = {1, 2};  // medium, 720p
    const auto multiComp = joinArgs(vid::ffmpegSegmentsArgs(vid::kCompress, selComp, info, "in.mp4", "out.mp4", two));
    CHECK(multiComp.find("[vscaled]") != std::string::npos);
    CHECK(multiComp.find("-vf") == std::string::npos);  // never mix -vf with -filter_complex

    int selAud[2] = {0, 0};  // opus
    const auto multiAud = joinArgs(vid::ffmpegSegmentsArgs(vid::kAudio, selAud, info, "in.mp4", "out.opus", two));
    CHECK(multiAud.find("concat=n=2:v=0:a=1[aout]") != std::string::npos);
    CHECK(multiAud.find("-vn") != std::string::npos);

    vid::Info noAud = info; noAud.audio = false;
    CHECK(vid::ffmpegSegmentsArgs(vid::kAudio, selAud, noAud, "in.mp4", "out.opus", two).empty());

    int selMute[2] = {0, 0};
    const auto multiMute = joinArgs(vid::ffmpegSegmentsArgs(vid::kMute, selMute, info, "in.mp4", "out.mp4", two));
    CHECK(multiMute.find("concat=n=2:v=1:a=0[vout]") != std::string::npos);
    CHECK(multiMute.find("-an") != std::string::npos);

    // Crop: fractions -> clamped even pixel box, filter text, and how it joins every export
    vid::Crop crop;
    CHECK(!crop.active());
    CHECK(vid::cropPixels(crop, info).w == 1280 && vid::cropPixels(crop, info).h == 720);
    CHECK(vid::cropFilter(crop, info) == "crop=1280:720:0:0");
    crop = {0.1, 0.1, 0.1, 0.1};
    CHECK(crop.active());
    const vid::CropRect cp = vid::cropPixels(crop, info);
    CHECK(cp.x == 128 && cp.y == 72 && cp.w == 1024 && cp.h == 576);
    CHECK(vid::cropFilter(crop, info) == "crop=1024:576:128:72");
    vid::Info odd = info;
    odd.w = 1279; odd.h = 719;
    const vid::CropRect op = vid::cropPixels(vid::Crop{}, odd);
    CHECK(op.x == 0 && op.y == 0 && op.w % 2 == 0 && op.h % 2 == 0 && op.x + op.w <= odd.w && op.y + op.h <= odd.h);
    vid::Crop edge;
    edge.l = edge.t = edge.r = edge.b = 1.0;
    const vid::CropRect ep = vid::cropPixels(edge, info);
    CHECK(ep.w >= 2 && ep.h >= 2 && ep.x + ep.w <= info.w && ep.y + ep.h <= info.h);
    const vid::Crop sq = vid::cropCentered(1.0, 1280, 720);
    CHECK(std::fabs((1 - sq.l - sq.r) * 1280 - 720) < 1e-6 && std::fabs((1 - sq.t - sq.b) * 720 - 720) < 1e-6);
    const vid::Crop wide = vid::cropCentered(16.0 / 9, 1280, 720);
    CHECK(std::fabs(wide.l) < 1e-9 && std::fabs(wide.t) < 1e-9);

    vid::Crop half;
    half.r = 0.5;  // keep the left half: 640×720
    CHECK(vid::outExt(vid::kTrim, selTrimCopy, "webm") == "webm");
    CHECK(vid::outExt(vid::kTrim, selTrimCopy, "webm", &half) == "mp4");
    CHECK(vid::outExt(vid::kMute, selMute, "webm", &half) == "mp4");
    const auto croppedCopy = joinArgs(vid::ffmpegSegmentsArgs(vid::kTrim, selTrimCopy, info, "in.mp4", "out.mp4", {{0.0, 10.0}}, &half));
    CHECK(croppedCopy.find("-vf crop=640:720:0:0") != std::string::npos);
    CHECK(croppedCopy.find("-c copy") == std::string::npos);
    CHECK(vid::exportNeedsReencode(vid::kTrim, selTrimCopy, {{0.0, 10.0}}, &half));
    const auto croppedMulti = joinArgs(vid::ffmpegSegmentsArgs(vid::kTrim, selTrimExact, info, "in.mp4", "out.mp4", two, &half));
    CHECK(croppedMulti.find("crop=640:720:0:0[vcrop]") != std::string::npos);
    CHECK(croppedMulti.find("-map [vcrop]") != std::string::npos);
    const auto croppedGif = joinArgs(vid::ffmpegSegmentsArgs(vid::kGif, selGif, info, "in.mp4", "out.gif", two, &half));
    CHECK(croppedGif.find("[vcrop]fps=10") != std::string::npos);
    const auto croppedComp = joinArgs(vid::ffmpegSegmentsArgs(vid::kCompress, selComp, info, "in.mp4", "out.mp4", {{0.0, 10.0}}, &half));
    CHECK(croppedComp.find("crop=640:720:0:0,scale=") != std::string::npos);
    const auto croppedMute = joinArgs(vid::ffmpegSegmentsArgs(vid::kMute, selMute, info, "in.mp4", "out.mp4", {{0.0, 10.0}}, &half));
    CHECK(croppedMute.find("-vf crop=640:720:0:0") != std::string::npos);
    CHECK(croppedMute.find("-c copy") == std::string::npos);
    const auto croppedAud = joinArgs(vid::ffmpegSegmentsArgs(vid::kAudio, selAud, info, "in.mp4", "out.opus", two, &half));
    CHECK(croppedAud.find("crop=") == std::string::npos);

    if (failures == 0) std::puts("video util: all ok");
    return failures ? 1 : 0;
}
