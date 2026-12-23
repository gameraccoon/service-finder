// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include "common_shared/nsd/nsd_utils.h"

#include "common_shared/cryptography/utils/identification_tags.h"

namespace NsdUtils
{
#if defined(WITH_TESTS)
	std::function<std::variant<Network::RawSocket, std::string>()> gOpenServerSocketMock;
	std::function<int32_t()> gGetTagRotationPeriodMock;
#endif

	std::variant<Network::RawSocket, std::string> openNsdServerSocket(const Network::AddressType addressType)
	{
#if defined(WITH_TESTS)
		if (gOpenServerSocketMock)
		{
			return gOpenServerSocketMock();
		}
#endif

		std::variant<Network::RawSocket, std::string> createSocketResult = createSocket(Network::SocketType::Udp, addressType);
		if (std::holds_alternative<std::string>(createSocketResult))
		{
			return std::get<std::string>(createSocketResult);
		}

		return std::get<Network::RawSocket>(createSocketResult);
	}

	int32_t getCurrentTagRotationPeriod() noexcept
	{
#if defined(WITH_TESTS)
		if (gGetTagRotationPeriodMock)
		{
			return gGetTagRotationPeriodMock();
		}
#endif // WITH_TESTS

		return Cryptography::IdentificationTagsUtils::getCurrentDayIndex();
	}
} // namespace NsdUtils
