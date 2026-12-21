#include <core/ConsoleSimulationApp.h>
#include <core/SimulationManager.h>
#include <entities/forcefields/Ocean.h>
#include <entities/forcefields/Uniform.h>
#include <sensors/scalar/DVL.h>

struct Manager : sf::SimulationManager
{
    void BuildScenario() override { EnableOcean(); }
};

int main()
{
    sf::ConsoleSimulationApp app("DVLNoiseTest", "./", std::make_unique<Manager>());
    auto* manager = app.GetSimulationManager();
    manager->RestartScenario();
    auto current = std::make_unique<sf::Uniform>(sf::Vector3(2, 2, 0));
    auto* flow = current.get();
    manager->GetOcean()->AddVelocityField(std::move(current));
    manager->GetOcean()->EnableVelocityFields();

    // An empty world provides a water ping without a bottom return.
    sf::DVL dvl("DVL", 30, true, -1, 1);
    dvl.SetRange(sf::Vector3(10, 10, 10), 0, 10);
    dvl.SetWaterLayer(1, 1, 3);
    dvl.SetNoise(0, 0, 0, 10, 0.05);
    dvl.Update(0.01);
    auto matches = [&](size_t channel, sf::Scalar expected)
    {
        return btFabs(dvl.GetSensorChannelDescription(channel).stdDev - expected) < 1e-6;
    };
    if(!matches(4, 0.25) || !matches(5, 0.25) || !matches(6, 0.05))
        return 1;

    flow->SetVelocity(sf::V0());
    dvl.SetNoise(0, 0, 0, 10, 0);
    dvl.Update(0.01);
    if(!matches(4, 0) || !matches(5, 0) || !matches(6, 0))
        return 2;
    return 0;
}
