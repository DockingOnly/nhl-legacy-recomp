// nhllegacy - ReXGlue Recompiled Project
//
// Motion-compensated frame interpolation for the game's movies: builds the frame halfway between
// two decoded frames, so 30 fps footage can play at 60.
//
// Block motion search on a three-level pyramid of the luma plane (16x16 blocks at full size), with
// symmetric vectors: a pixel p of the middle frame comes from p - d in the first frame and p + d in
// the second, so every pixel of the middle frame has a source and there are no holes. Vectors are
// median-filtered; each 4x4 piece then takes whichever of its four nearest blocks' vectors matches
// best there, which keeps the edge between two things moving differently straight. Where the two matched samples disagree, or the block matched badly, it falls back to the
// plain average of the two frames; a scene cut or a frame the search can't follow (a fast zoom)
// gives a copy of the first frame, as 30 fps would.
//
// Plain C++ with SSE2, no game code: tools/movie-interp-test runs it on .y4m dumps.

#pragma once

#include <cstdint>
#include <memory>

namespace nhllegacy::motion {

struct Plane {
  const uint8_t* data;
  int stride;  // bytes from one row to the next (may be negative for bottom-up frames)
};

struct MutablePlane {
  uint8_t* data;
  int stride;
};

// A 4:2:0 frame: Y is width x height, U and V are width/2 x height/2.
struct Frame {
  Plane y, u, v;
};

struct MutableFrame {
  MutablePlane y, u, v;
};

struct Stats {
  bool scene_cut = false;  // most blocks unmatched
  bool repeated = false;   // out is a copy of a (a scene cut)
  double mean_error = 0;   // mean absolute luma difference of the matched blocks, per pixel
  double doubt = 0;        // mean share of doubtful pixels around each 4x4 piece (0-1)
  double mean_motion = 0;  // mean vector length, full-size pixels per frame
  double ms = 0;           // time taken
};

class Interpolator {
 public:
  Interpolator();
  ~Interpolator();
  Interpolator(const Interpolator&) = delete;
  Interpolator& operator=(const Interpolator&) = delete;

  // Writes the frame halfway between a and b to out. width and height must be even.
  Stats Midpoint(int width, int height, const Frame& a, const Frame& b, const MutableFrame& out);

 private:
  struct State;
  std::unique_ptr<State> state_;
};

}  // namespace nhllegacy::motion
