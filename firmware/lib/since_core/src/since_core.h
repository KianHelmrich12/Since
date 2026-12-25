// SPDX-License-Identifier: GPL-3.0-or-later
// since_core – hardwarefreie Kernlogik. Keine Arduino-/ESP-IDF-Header einbinden!
#pragma once

#include "api.h"
#include "battery.h"
#include "civil.h"
#include "config.h"
#include "cycle.h"
#include "elapsed.h"
#include "format.h"
#include "framing.h"
#include "i18n.h"
#include "milestones.h"
#include "refresh.h"
#include "schedule.h"
#include "screen.h"
#include "setup.h"
#include "temperature.h"
#include "tz.h"
#include "update.h"
#include "wake.h"

namespace since {

const char* coreVersion();

}  // namespace since
