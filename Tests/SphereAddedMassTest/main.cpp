#include <core/ConsoleSimulationApp.h>
#include <core/SimulationManager.h>
#include <entities/solids/Polyhedron.h>
#include <entities/solids/Sphere.h>
#include <cmath>
#include <cstdio>

class SphereTestManager : public sf::SimulationManager
{
public:
    using SimulationManager::SimulationManager;

    void BuildScenario() override
    {
        CreateMaterial("Solid", 2000, 0);
        EnableOcean();
    }
};

bool CheckAddedMass(const sf::SolidEntity& body, sf::Scalar radius)
{
    // In potential flow the added mass is half the mass of the displaced water.
    const sf::Scalar expected = 0.5 * 1000 * (4.0 / 3.0) * M_PI * radius * radius * radius;
    const sf::Vector3 added = body.GetAddedMass();
    for(int axis = 0; axis < 3; ++axis)
    {
        if(!(std::abs(added[axis] / expected - 1) < 1e-5))
        {
            std::fprintf(stderr, "Radius %g, axis %d: expected %g kg, got %g kg\n",
                         radius, axis, expected, added[axis]);
            return false;
        }
    }
    return true;
}

int main()
{
    auto manager = std::make_unique<SphereTestManager>(200, sf::Solver::SI, sf::CollisionFilter::EXCLUSIVE);
    sf::ConsoleSimulationApp app("Sphere added mass", DATA_DIR_PATH, std::move(manager));
    app.SetMaxPhysicsThreads(1);
    app.GetSimulationManager()->RestartScenario();

    bool passed = true;
    for(sf::Scalar radius : {0.25, 0.5, 1.0, 2.0})
    {
        sf::Sphere sphere("Sphere", sf::PhysicsSettings(), radius, sf::I4(), "Solid", "");
        passed &= CheckAddedMass(sphere, radius);
    }
    sf::Polyhedron mesh("Mesh", sf::PhysicsSettings(), DATA_DIR_PATH "sphere_R=1.obj", 0.5,
                        sf::I4(), "Solid", "", -1, sf::GeometryApproxType::SPHERE);
    passed &= CheckAddedMass(mesh, 0.5);
    return passed ? 0 : 1;
}
