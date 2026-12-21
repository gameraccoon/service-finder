// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include "common_shared/utils/console_input.h"

#include <iostream>

namespace CommonUtils
{
	std::optional<std::string> readLine(const std::string_view prompt)
	{
		std::cout << prompt << std::flush;

		std::string line;
		if (!std::getline(std::cin, line))
		{
			return std::nullopt;
		}

		if (!line.empty() && line.back() == '\r')
		{
			line.pop_back();
		}

		return line;
	}
} // namespace CommonUtils
