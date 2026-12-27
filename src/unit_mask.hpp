#pragma once

#include <array>
#include <bit>
#include <cassert>
#include <cstdint>

// Each bit names a roster slot, independent of the size of an order.
// Four 32-bit words keep LAN commands padding-free on the wire.
struct UnitMask
{
	static constexpr int capacity = 128;
	static constexpr int squadLimit = 64;
	std::array<std::uint32_t,capacity/32> words{};

	constexpr UnitMask(std::uint64_t low = 0) : words{std::uint32_t(low),std::uint32_t(low>>32)} {}
	static constexpr UnitMask One(unsigned slot)
	{
		UnitMask result;
		result.Add(slot);
		return result;
	}
	constexpr void Add(unsigned slot)
	{
		assert(slot<capacity);
		words[slot/32] |= 1u<<(slot%32);
	}
	constexpr bool Contains(unsigned slot) const
	{
		assert(slot<capacity);
		return words[slot/32] & (1u<<(slot%32));
	}
	constexpr explicit operator bool() const { return (words[0]|words[1]|words[2]|words[3])!=0; }
	constexpr int Count() const
	{
		int count = 0;
		for (auto word : words) count += std::popcount(word);
		return count;
	}
	// Visit set bits in increasing slot order on every peer.
	constexpr unsigned First() const
	{
		for (unsigned i=0;i<words.size();++i)
			if (words[i]) return i*32+unsigned(std::countr_zero(words[i]));
		return capacity;
	}
	constexpr void DropFirst()
	{
		for (auto& word : words)
			if (word) { word &= word-1; break; }
	}
	constexpr bool operator==(const UnitMask&) const = default;
	constexpr UnitMask& operator|=(UnitMask other)
	{
		for (unsigned i=0;i<words.size();++i) words[i] |= other.words[i];
		return *this;
	}
	constexpr UnitMask& operator&=(UnitMask other)
	{
		for (unsigned i=0;i<words.size();++i) words[i] &= other.words[i];
		return *this;
	}
	friend constexpr UnitMask operator~(UnitMask value)
	{
		for (auto& word : value.words) word = ~word;
		return value;
	}
	friend constexpr UnitMask operator|(UnitMask a, UnitMask b) { return a |= b; }
	friend constexpr UnitMask operator&(UnitMask a, UnitMask b) { return a &= b; }
};
static_assert(sizeof(UnitMask)==16 && UnitMask::squadLimit<=UnitMask::capacity);
