// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "LanTransport.h"
#include "../../third_party/nayuki-qrcodegen/qrcodegen.hpp"
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace armix::remote {
// Encodes only the complete, single-use phone controller private link without shortening or
// modifying its TLS identity or token. No logging, storage or network access.
struct RemoteInviteQrMatrix {
    static constexpr int quiet = 4;
    int dimension = 0;
    std::vector<std::uint8_t> modules;
    bool dark(int x, int y) const noexcept {
        return x >= 0 && y >= 0 && x < dimension && y < dimension &&
            modules[static_cast<std::size_t>(y) * dimension + x] != 0;
    }
};
inline std::optional<RemoteInviteQrMatrix> makeRemoteInviteQrMatrix(std::string_view privateLink) {
    const auto invite = LanInvite::parsePhoneLink(privateLink);
    if (!invite) return std::nullopt;
    try {
        using qrcodegen::QrCode;
        const std::vector<std::uint8_t> bytes(privateLink.begin(), privateLink.end());
        const auto code = QrCode::encodeBinary(bytes, QrCode::Ecc::MEDIUM);
        RemoteInviteQrMatrix matrix;
        matrix.dimension = code.getSize() + 2 * RemoteInviteQrMatrix::quiet;
        matrix.modules.resize(static_cast<std::size_t>(matrix.dimension) * matrix.dimension);
        for (int y = 0; y < code.getSize(); ++y)
            for (int x = 0; x < code.getSize(); ++x)
                matrix.modules[static_cast<std::size_t>(y + matrix.quiet) * matrix.dimension + x + matrix.quiet]
                    = static_cast<std::uint8_t>(code.getModule(x, y));
        return matrix;
    } catch (...) {
        return std::nullopt; // No phone pairing image; show unavailable.
    }
}
} // namespace armix::remote
