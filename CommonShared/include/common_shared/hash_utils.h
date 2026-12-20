// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <type_traits>

namespace Hash
{
	namespace Internal
	{
#if SIZE_MAX > 0xffffffffULL
		constexpr std::size_t mixSizeT(std::uint64_t value) noexcept
		{
			value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9ULL;
			value = (value ^ (value >> 27)) * 0x94d049bb133111ebULL;
			value = value ^ (value >> 31);
			return static_cast<std::size_t>(value);
		}

		constexpr std::size_t combineSeed(std::size_t seed, std::size_t value) noexcept
		{
			seed ^= value + 0x9e3779b97f4a7c15ULL + (seed << 6) + (seed >> 2);
			return seed;
		}
#else
		constexpr std::size_t mixSizeT(std::uint32_t value) noexcept
		{
			value = ((value >> 16) ^ value) * 0x45d9f3bu;
			value = ((value >> 16) ^ value) * 0x45d9f3bu;
			value = (value >> 16) ^ value;
			return static_cast<std::size_t>(value);
		}

		constexpr std::size_t combineSeed(std::size_t seed, std::size_t value) noexcept
		{
			seed ^= value + 0x9e3779b9u + (seed << 6) + (seed >> 2);
			return seed;
		}
#endif

		template<typename T>
		constexpr std::size_t mixElement(T x) noexcept
		{
			using UnsignedT = std::make_unsigned_t<std::remove_cv_t<T>>;
			const UnsignedT ux = static_cast<UnsignedT>(x);

#if SIZE_MAX > 0xffffffffULL
			if constexpr (sizeof(UnsignedT) <= sizeof(std::uint64_t))
			{
				return mixSizeT(static_cast<std::uint64_t>(ux));
			}
			else
			{
				// Fallback if an exotic integral type is wider than 64 bits
				std::size_t acc = static_cast<std::size_t>(ux);
				for (std::size_t shift = sizeof(std::size_t) * 8; shift < sizeof(UnsignedT) * 8; shift += sizeof(std::size_t) * 8)
				{
					acc = combineSeed(acc, mixSizeT(static_cast<std::uint64_t>(ux >> shift)));
				}
				return mixSizeT(static_cast<std::uint64_t>(acc));
			}
#else
			if constexpr (sizeof(UnsignedT) <= sizeof(std::uint32_t))
			{
				return mixSizeT(static_cast<std::uint32_t>(ux));
			}
			else
			{
				// Fold upper 32-bit half (e.g., uint64_t on a 32-bit platform) before mixing
				const std::uint32_t lo = static_cast<std::uint32_t>(ux);
				const std::uint32_t hi = static_cast<std::uint32_t>(ux >> 32);
				return mixSizeT(lo ^ mixSizeT(hi));
			}
#endif
		}
	} // namespace Internal

	template<typename T>
		requires(std::is_integral_v<T> && !std::is_same_v<std::remove_cv_t<T>, bool>)
	constexpr std::size_t hashSpan(std::span<const T> span) noexcept
	{
		std::size_t seed = span.size();
		for (T x : span)
		{
			seed = Internal::combineSeed(seed, Internal::mixElement(x));
		}
		return seed;
	}

	constexpr std::size_t hashSpan(std::span<const std::byte> span) noexcept
	{
		std::size_t seed = span.size();
		for (const std::byte b : span)
		{
			seed = Internal::combineSeed(seed, Internal::mixElement(std::to_integer<unsigned char>(b)));
		}
		return seed;
	}
} // namespace Hash
