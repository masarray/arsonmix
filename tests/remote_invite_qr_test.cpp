// SPDX-License-Identifier: AGPL-3.0-only
// Emits only a synthetic, non-usable fixture image. Independent zbar decoding
// must reproduce the exact full invitation (see verify_remote_invite_qr.py).
#include "../src/remote/RemoteInviteQr.h"
#include <fstream>
#include <iostream>
#include <string>
int main(int argc, char** argv) {
    using namespace armix::remote;
    if (argc != 2) return 1;
    const std::string fixture = "arsonremote://192.168.1.8:43123/v1#" +
        std::string(64, 'a') + ":" + std::string(32, 'b');
    if (makeRemoteInviteQrMatrix("") || makeRemoteInviteQrMatrix("https://example.invalid") || makeRemoteInviteQrMatrix("arsonlink://192.168.1.8:43123/v1#" + std::string(64, 'a') + ":" + std::string(32, 'b'))) return 2;
    auto qr = makeRemoteInviteQrMatrix(fixture);
    if (!qr || qr->dimension < 29) return 3;
    for (int y = 0; y < qr->dimension; ++y)
        for (int x = 0; x < qr->dimension; ++x)
            if ((x < qr->quiet || y < qr->quiet || x >= qr->dimension - qr->quiet || y >= qr->dimension - qr->quiet) && qr->dark(x,y)) return 4;
    constexpr int scale = 5;
    const int size = qr->dimension * scale;
    std::ofstream file(argv[1], std::ios::binary);
    if (!file) return 5;
    file << "P5\n" << size << ' ' << size << "\n255\n";
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x)
            file.put(qr->dark(x / scale, y / scale) ? char(0) : char(255));
    if (!file) return 6;
    std::cout << "ARSONLINK_INVITE_QR_MATRIX_QUIET_ZONE_PASS\n";
}
