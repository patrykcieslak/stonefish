#include <core/ConsoleSimulationApp.h>
#include <core/SimulationManager.h>
#include <entities/solids/Cylinder.h>
#include <cmath>
#include <cstdio>

class CylinderTestManager : public sf::SimulationManager
{
public:
    using SimulationManager::SimulationManager;

    void BuildScenario() override
    {
        CreateMaterial("Solid", 2000, 0);
        EnableOcean();
    }
};

class TestCylinder : public sf::Cylinder
{
public:
    using Cylinder::Cylinder;

    // Rotate the mesh in the CG frame to exercise all three proxy axes.
    void Align(const sf::Quaternion& rotation)
    {
        T_CG2C_.setRotation(rotation);
        ComputeCylindricalApprox();
    }
};

int main()
{
    auto manager = std::make_unique<CylinderTestManager>(200, sf::Solver::SI, sf::CollisionFilter::EXCLUSIVE);
    sf::ConsoleSimulationApp app("Cylinder added inertia", DATA_DIR_PATH, std::move(manager));
    app.SetMaxPhysicsThreads(1);
    app.GetSimulationManager()->RestartScenario();

    const sf::Quaternion rotations[] = {sf::Quaternion(sf::Vector3(0,1,0), M_PI_2),
                                       sf::Quaternion(sf::Vector3(1,0,0), M_PI_2), sf::IQ()};
    bool passed = true;
    for(sf::Scalar length : {1.0, 2.0})
    {
        TestCylinder cylinder("Cylinder", sf::PhysicsSettings(), 0.1, length, sf::I4(), "Solid", "");
        for(int axis = 0; axis < 3; ++axis)
        {
            cylinder.Align(rotations[axis]);
            const sf::Vector3 mass = cylinder.GetAddedMass();
            const sf::Vector3 inertia = cylinder.GetAddedInertia();
            for(int i = 0; i < 3; ++i)
            {
                const sf::Scalar expected = i == axis ? 0 : mass[i] * length * length / 12;
                if(!(mass[i] > 0 && std::abs(inertia[i] - expected) < 1e-6))
                {
                    std::fprintf(stderr, "Length %g, axis %d, component %d: expected %g, got %g\n",
                                 length, axis, i, expected, inertia[i]);
                    passed = false;
                }
            }
        }
    }
    return passed ? 0 : 1;
}
