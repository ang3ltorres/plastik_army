#pragma once

#include "world.hpp"

class Object : public WorldEntity
{
public:
	void Update(float seconds, std::minstd_rand& random) override;

	explicit Object(simplegl::Vec3 start) : position(start) {}

	simplegl::Vec3 position;
};

class PetrolBarrel final : public Object
{
public:
	PetrolBarrel(simplegl::Vec3 start, const simplegl::Mesh3D& intact_model,
		const simplegl::Mesh3D& destroyed_model, const simplegl::Mesh3D& particle_model);

	[[nodiscard]] std::optional<float> ShotIntersection(simplegl::Vec3 start, simplegl::Vec3 step) const override;
	void Hit() override;
	void Explode() noexcept;
	void Destroy() noexcept;
	void Update(float seconds, std::minstd_rand& random) override;
	[[nodiscard]] ActorPose NetworkPose() const override;
	void SetNetworkPose(const ActorPose& pose) override;
	void Draw(const DrawContext& context) const override;

	static constexpr int hits_to_destroy = 5;

	const simplegl::Mesh3D& intact_mesh;
	const simplegl::Mesh3D& destroyed_mesh;
	const simplegl::Mesh3D& particle;
	int hits{};
	float phase{}; // 0 intact, (0, 1) exploding, 1 wreck.
};
