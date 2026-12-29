#pragma once

#include "../game.hpp"

#include <cmath>
#include <cstring>
#include <numeric>
#include <source_location>
#include <stdexcept>
#include <type_traits>
#include <utility>

// Each list of fields describes both directions. Runtime pointers, GL and
// Jolt objects, ownership and container layout never appear in the stream.
namespace savegame
{
inline void Require(bool valid, const std::source_location& at = std::source_location::current())
{
	if (!valid) throw std::runtime_error(std::string("Invalid snapshot at ")+at.file_name()+" "+std::to_string(at.line()));
}

struct Archive
{
	bool reading;
	std::span<const std::byte> input;
	std::vector<std::byte> output;
	std::size_t budget = 64u<<20;

	explicit Archive(bool load, std::span<const std::byte> bytes = {}) : reading(load), input(bytes)
	{
		if (!load) output.reserve(256*1024);
	}

	void Bytes(void* address, std::size_t size)
	{
		if (!size) return;
		if (reading)
		{
			Require(size<=input.size());
			std::memcpy(address,input.data(),size);
			input = input.subspan(size);
		}
		else
		{
			Require(size<=SaveInfo::maxRaw-output.size());
			const auto* first = static_cast<const std::byte*>(address);
			output.insert(output.end(),first,first+size);
		}
	}

	template<class T> requires std::is_arithmetic_v<T>
	void Field(T& x)
	{
		Bytes(&x,sizeof x);
		if constexpr (std::is_floating_point_v<T>) Require(std::isfinite(x));
	}
	void Field(bool& value)
	{
		std::uint8_t flag = reading ? 0 : std::uint8_t(value);
		Field(flag);
		Require(flag<=1);
		if (reading) value = flag!=0;
	}
	template<class T> requires std::is_enum_v<T>
	void Field(T& x)
	{
		std::underlying_type_t<T> n = reading ? 0 : static_cast<std::underlying_type_t<T>>(x);
		Field(n);
		Require(std::cmp_less_equal(n,Last(T{})) && !std::cmp_less(n,0));
		if (reading) x = T(n);
	}

	template<class T, std::size_t N> void Field(std::array<T,N>& array)
	{
		if constexpr (std::is_integral_v<T> && !std::is_same_v<T,bool>) Bytes(array.data(),N*sizeof(T));
		else for (auto& x : array) Field(x);
	}

	template<class T, class Codec> void Optional(std::optional<T>& item, Codec codec)
	{
		bool present = item.has_value();
		Field(present);
		if (reading)
		{
			if (present) item.emplace();
			else item.reset();
		}
		if (present) codec(*item);
	}

	template<class T> void Field(std::optional<T>& item)
	{
		Optional(item,[&](T& value) { Field(value); });
	}

	// Check the count and total allocation before any variable-size resize.
	unsigned Count(std::size_t size, unsigned limit, std::size_t stride = 1)
	{
		unsigned count = unsigned(size);
		Field(count);
		Require(count<=limit && (!reading || (count<=input.size() && count<=budget/stride)));
		if (reading) budget -= stride*count;
		return count;
	}

	template<class List, class Codec> void ListOf(List& items, unsigned limit, Codec codec)
	{
		const auto count = Count(items.size(),limit,sizeof(typename List::value_type));
		if (reading) items.resize(count);
		for (auto& item : items) codec(item);
	}
	template<class T> void Vector(std::vector<T>& items, unsigned limit)
	{
		if constexpr (std::is_integral_v<T> && !std::is_same_v<T,bool>)
		{
			const auto count = Count(items.size(),limit,sizeof(T));
			if (reading) items.resize(count);
			Bytes(items.data(),count*sizeof(T));
		}
		else ListOf(items,limit,[&](T& item){ Field(item); });
	}

	template<class... T> void operator()(T&... values) { (Field(values),...); }
	void Field(simplegl::Vec3& p) { (*this)(p.x,p.y,p.z); }
	void Field(simplegl::Mat4& m) { Field(m.values); }
	void Field(simplegl::Color& c) { (*this)(c.r,c.g,c.b,c.a); }
	void Field(UnitMask& mask) { Field(mask.words); }
	void Field(UnitRates& rates) { (*this)(rates.move,rates.fire); }
	void Field(Glue& glue) { Field(glue.ticks); }
	void Field(GunPose& gun) { (*this)(gun.yaw,gun.pitch); }
	void Field(std::minstd_rand& engine);

	static unsigned Last(simplegl::CharacterMotion::Support) { return unsigned(simplegl::CharacterMotion::Support::air); }
	static unsigned Last(Team) { return maxArmies-1; }
	static unsigned Last(Motion) { return unsigned(Motion::Prone); }
	static unsigned Last(Weapon) { return unsigned(Weapon::Missile); }
	static unsigned Last(Rank) { return unsigned(Rank::Paratrooper); }
	static unsigned Last(VehicleKind) { return unsigned(VehicleKind::Dumdum); }
	static unsigned Last(Structure) { return unsigned(Structure::HQ); }
	static unsigned Last(Trap) { return unsigned(Trap::Tacks); }
	static unsigned Last(Kit) { return unsigned(Kit::FirstAid); }
	static unsigned Last(RadioPower) { return unsigned(RadioPower::BombingRun); }
	static unsigned Last(ResourceKind) { return unsigned(ResourceKind::Energy); }
	static unsigned Last(Facility) { return unsigned(Facility::HQ); }
	static unsigned Last(Construction::Blocker) { return unsigned(Construction::Blocker::Funds); }
	static unsigned Last(Shot::Control) { return unsigned(Shot::Control::Autonomous); }
	static unsigned Last(Explosion::Kind) { return unsigned(Explosion::Demolition); }
	static unsigned Last(Commander::Contact::Source) { return unsigned(Commander::Contact::Source::Emplacement); }
	static unsigned Last(Alarm::Kind) { return unsigned(Alarm::Home); }
};

// A removed structure leaves a gap in the physics handle table. Recreate
// the shapes using gameplay code, then put them back at the original IDs.
// Projectiles in flight keep excluding the right hull and turret.
struct Colliders
{
	simplegl::PhysicsWorld& world;
	std::vector<std::size_t> handles;
	std::size_t total;

	Colliders(Archive& a, simplegl::PhysicsWorld& physics) : world(physics), total(world.kinematic_count())
	{
		a(total);
		Require(total>=world.kinematic_count() && total<=(1u<<22));
		if (a.reading)
		{
			handles.resize(world.kinematic_count());
			std::iota(handles.begin(),handles.end(),std::size_t{});
		}
	}
	void Add(std::size_t current, std::size_t saved)
	{
		Require(current==handles.size() && saved<total);
		handles.push_back(saved);
	}
	void Finish() { world.restore_kinematic_handles(handles,total); }
};

void Structures(Archive& a, Mission& m, Colliders& bodies);
void Vehicles(Archive& a, Mission& m, Colliders& bodies);
void Actors(Archive& a, Mission& m, const SaveInfo& info);
void Battle(Archive& a, Game& game);
}
