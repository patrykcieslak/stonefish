#include <actuators/Rudder.h>
#include <core/ConsoleSimulationApp.h>
#include <core/SimulationManager.h>
#include <entities/forcefields/Ocean.h>
#include <entities/forcefields/Uniform.h>
#include <entities/solids/Box.h>
#include <cmath>
#include <limits>

struct TestManager : sf::SimulationManager
{
    void BuildScenario() override
    {
        EnableOcean();
        CreateMaterial("Steel", 7800, 0.1);
    }
};

int main()
{
    sf::ConsoleSimulationApp app("RudderProfileDragTest", "./", std::make_unique<TestManager>());
    auto* sim = app.GetSimulationManager();
    sim->RestartScenario();
    auto* ocean = sim->GetOcean();
    ocean->EnableVelocityFields();
    auto flow = std::make_unique<sf::Uniform>(sf::V0());
    auto* current = flow.get();
    ocean->AddVelocityField(std::move(flow));

    auto box = [](const char* name) {
        return std::make_unique<sf::Box>(name, sf::PhysicsSettings{}, sf::Vector3(1, 1, 1), sf::I4(), "Steel", "");
    };
    auto* body = sim->AddSolidEntity(box("Body"), sf::Transform(sf::IQ(), sf::Vector3(0, 0, 5)));
    constexpr sf::Scalar area = 0.2, cd = 0.03;
    sf::Rudder rudder("Rudder", box("Blade"), area, 1, cd, 0.7, 0.5);
    rudder.AttachToSolid(body, sf::I4());

    // Measure only the force added by the actuator, without stepping the world.
    auto force = [&](sf::Scalar speed) {
        current->SetVelocity(sf::Vector3(speed, 0, 0));
        const auto before = body->GetAppliedForce();
        rudder.Update(0.01);
        return body->GetAppliedForce() - before;
    };
    if(!force(2).isZero() || !rudder.SetProfileDragEnabled(true))
        return 1;
    for(int speed : {-2, 0, 1, 2})
    {
        const auto expected = 0.5 * ocean->GetLiquid().density * area * cd * speed * std::abs(speed);
        if(!(force(speed).distance(sf::Vector3(expected, 0, 0)) < 1e-5))
            return 2;
    }
    if(!rudder.SetProfileDragEnabled(false) || !force(2).isZero())
        return 3;

    for(auto invalid : {sf::Scalar(-1), std::numeric_limits<sf::Scalar>::quiet_NaN()})
    {
        sf::Rudder bad("Invalid", box("InvalidBlade"), area, 1, invalid, 0.7, 0.5);
        if(bad.SetProfileDragEnabled(true))
            return 4;
    }
    return 0;
}
