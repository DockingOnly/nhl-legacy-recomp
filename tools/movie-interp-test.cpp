// movie-interp-test: runs the movie interpolator (src/nhllegacy_motion.cpp) on a .y4m (yuv420p)
// and writes a .y4m at twice the frame rate: each source frame, then the midpoint to the next.
//
//   movie-interp-test <in.y4m> <out.y4m> [first frame] [frame count]
//
// Prints each midpoint's stats (scene cut, mean error, mean motion, time).

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "../src/nhllegacy_motion.h"

namespace {

bool ReadLine(std::FILE* f, std::string& line) {
  line.clear();
  for (int c; (c = std::fgetc(f)) != EOF;) {
    if (c == '\n') return true;
    line += static_cast<char>(c);
  }
  return !line.empty();
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) {
    std::fprintf(stderr, "usage: movie-interp-test <in.y4m> <out.y4m> [first] [count]\n");
    return 2;
  }
  const int first = argc > 3 ? std::atoi(argv[3]) : 0;
  const int count = argc > 4 ? std::atoi(argv[4]) : 1 << 30;
  std::FILE* in = std::fopen(argv[1], "rb");
  std::FILE* out = std::fopen(argv[2], "wb");
  if (!in || !out) {
    std::fprintf(stderr, "can't open files\n");
    return 1;
  }
  std::string header;
  ReadLine(in, header);
  int w = 0, h = 0;
  for (size_t i = 0; i < header.size(); ++i) {
    if (header[i] == ' ' && i + 1 < header.size()) {
      if (header[i + 1] == 'W') w = std::atoi(header.c_str() + i + 2);
      if (header[i + 1] == 'H') h = std::atoi(header.c_str() + i + 2);
    }
  }
  std::fprintf(out, "YUV4MPEG2 W%d H%d F60000:1001 Ip A1:1 C420jpeg\n", w, h);
  const size_t ysz = static_cast<size_t>(w) * h, csz = ysz / 4, fsz = ysz + 2 * csz;
  std::vector<uint8_t> prev(fsz), cur(fsz), mid(fsz);
  auto frame = [&](std::vector<uint8_t>& b) {
    return nhllegacy::motion::Frame{{b.data(), w}, {b.data() + ysz, w / 2}, {b.data() + ysz + csz, w / 2}};
  };
  auto write = [&](const std::vector<uint8_t>& b) {
    std::fputs("FRAME\n", out);
    std::fwrite(b.data(), 1, fsz, out);
  };
  nhllegacy::motion::Interpolator interp;
  std::string line;
  int index = 0, written = 0;
  bool have_prev = false;
  double total_ms = 0;
  while (written < count && ReadLine(in, line)) {
    if (std::fread(cur.data(), 1, fsz, in) != fsz) break;
    if (index++ < first) continue;
    if (have_prev) {
      const nhllegacy::motion::MutableFrame m{{mid.data(), w}, {mid.data() + ysz, w / 2}, {mid.data() + ysz + csz, w / 2}};
      const auto st = interp.Midpoint(w, h, frame(prev), frame(cur), m);
      total_ms += st.ms;
      std::printf("%d: cut=%d rep=%d doubt=%.3f err=%.2f motion=%.2f ms=%.2f\n", index - 1, st.scene_cut ? 1 : 0, st.repeated ? 1 : 0, st.doubt,
                  st.mean_error, st.mean_motion, st.ms);
      write(mid);
    }
    write(cur);
    ++written;
    prev.swap(cur);
    have_prev = true;
  }
  std::printf("frames %d, mean %.2f ms per midpoint\n", written, written > 1 ? total_ms / (written - 1) : 0.0);
  std::fclose(in);
  std::fclose(out);
  return 0;
}
