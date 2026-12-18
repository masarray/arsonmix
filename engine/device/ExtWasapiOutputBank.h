// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "DlmsWasapiSink.h"
#include "PreparedExtOutputBank.h"

namespace armix::device {
using ExtWasapiOutputBank=PreparedExtOutputBank<DlmsWasapiSink>;
}
