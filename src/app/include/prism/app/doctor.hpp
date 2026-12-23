// SPDX-License-Identifier: MIT
// Prism app — `prism doctor` environment diagnostics (PLAN.md T7.3).
#pragma once

#include <string>
#include <vector>

namespace prism::app {

enum class CheckStatus { Ok, Warn, Fail };

struct DoctorCheck {
  std::string name;
  CheckStatus status = CheckStatus::Ok;
  std::string detail;
};

struct DoctorReport {
  std::vector<DoctorCheck> checks;
  int ok_count() const;
  int warn_count() const;
  int fail_count() const;
  bool failed() const { return fail_count() > 0; }
};

/// Run diagnostic checks for fonts, shells/shell integration, config, Omarchy
/// integration and Wayland/X11 display features. Headless-safe (QtCore only).
DoctorReport run_doctor();
std::string format_doctor_report(const DoctorReport& report);

}  // namespace prism::app
