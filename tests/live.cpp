// Generate two MSO1 records for legacy desktop interoperability tests.
#include "stream.hpp"
#include <cstdio>
int main() {
  Frame frame{};
  frame.scale = .043025f;
  memcpy(frame.serial, "4302534450012345678", 20);
  for (int j = 0; j < 1024; j++) {
    frame.raw[3 * j] = j & 63;
    frame.raw[3 * j + 1] = (j >> 6) | ((j & 3) << 4);
    frame.raw[3 * j + 2] = (j >> 2) & 63;
  }
  for (unsigned seq : {42u, 44u}) {
    LivePacket packet;
    frame.forced = seq == 44;
    packet.fill(frame, seq, false);
    if (fwrite(packet.bytes, 1, sizeof packet.bytes, stdout) !=
        sizeof packet.bytes)
      return 1;
  }
}
