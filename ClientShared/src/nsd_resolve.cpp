// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include "client_shared/nsd_resolve.h"

#include <utility>

namespace ClientShared
{
	std::optional<std::string> resolveFirstNsdServer(
		const ServiceFinder::Client::NsdClientConfig& config,
		std::optional<NsdUtils::DiscoveryResult>& outResult
	)
	{
		outResult.reset();

		return ServiceFinder::Client::runNsdClient(
			config,
			[&outResult](NsdUtils::DiscoveryResult&& result) {
				if (result.state != NsdUtils::DiscoveryState::Added || outResult.has_value())
				{
					return;
				}

				outResult.emplace(std::move(result));
			}
		);
	}
} // namespace ClientShared
