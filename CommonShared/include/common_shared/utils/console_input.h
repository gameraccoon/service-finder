// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace CommonUtils
{
	[[nodiscard]] std::optional<std::string> readLine(std::string_view prompt);
} // namespace CommonUtils
