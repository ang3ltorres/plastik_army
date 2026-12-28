#pragma once

// A source, a load and a salvage pool always contain one material. IDs
// identify individual pickups, never their value or their resource type.
enum class ResourceKind : unsigned char { Plastik, Energy };

constexpr const char* ResourceName(ResourceKind kind)
{
	return kind==ResourceKind::Energy ? "ENERGY" : "PLASTIK";
}
