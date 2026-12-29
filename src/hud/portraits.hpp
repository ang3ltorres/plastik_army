#pragma once

#include "../production.hpp"

// Indices in the six-column PC portrait sheet, in gameplay enum order.
inline int Portrait(VehicleKind kind)
{
	constexpr int icons[]{29,26,30,10,24,25,27,28,14};
	static_assert(std::size(icons)==std::size(fleet));
	return icons[unsigned(kind)];
}

inline int Portrait(Rank rank)
{
	constexpr int icons[]{12,13,15,17,16,18,19,16,12,20,11};
	static_assert(std::size(icons)==unsigned(Rank::Paratrooper)+1);
	return icons[unsigned(rank)];
}

inline int Portrait(Structure kind)
{
	constexpr int icons[]{1,27,22,8,8,5,4,6,20,8,3,10,2,0};
	static_assert(std::size(icons)==unsigned(Structure::HQ)+1);
	return icons[unsigned(kind)];
}

inline int Portrait(const Recruitment& order)
{
	if (order.hqLevel) return order.hqLevel==2 ? 31 : 32;
	if (order.upgrade) return order.Site()==Facility::Garage ? 34 : 33;
	return order.vehicle ? Portrait(*order.vehicle) : Portrait(order.rank);
}
