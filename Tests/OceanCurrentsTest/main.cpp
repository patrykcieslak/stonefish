#include <actuators/Thruster.h>
#include <core/ConsoleSimulationApp.h>
#include <core/SimulationManager.h>
#include <entities/forcefields/Ocean.h>
#include <entities/forcefields/Uniform.h>
#include <entities/solids/Box.h>

struct TestManager : sf::SimulationManager
{
    void BuildScenario() override { EnableOcean(); }
};

struct CountingCurrent : sf::Uniform
{
    explicit CountingCurrent(int& count) : sf::Uniform(sf::Vector3(1, 0, 0)), rendered(count) {}
    std::vector<sf::Renderable> Render(sf::VelocityFieldUBO& data) override
    {
        ++rendered;
        return Uniform::Render(data);
    }
    int& rendered;
};

struct CountingThruster : sf::Thruster
{
    CountingThruster(const char* name, int& count)
        : Thruster(name, std::make_unique<sf::Box>(name, sf::PhysicsSettings{}, sf::Vector3(1, 1, 1),
                                                   sf::I4(), "Steel", ""),
                   std::make_unique<sf::ZeroOrder>(), std::make_unique<sf::QuadraticThrust>(1, 1),
                   0.2, true, 100), visited(count) {}

    sf::LinkActuatorType GetLinkActuatorType() const override
    {
        ++visited;
        return Thruster::GetLinkActuatorType();
    }
    int& visited;
};

int main()
{
    int rendered = 0, visited = 0;
    sf::ConsoleSimulationApp app("OceanCurrentsTest", "./", std::make_unique<TestManager>());
    app.GetSimulationManager()->RestartScenario();
    auto* ocean = app.GetSimulationManager()->GetOcean();
    app.GetSimulationManager()->CreateMaterial("Steel", 7800, 0.1);
    std::vector<std::unique_ptr<sf::Actuator, sf::ActuatorDeleter>> actuators;
    for(auto name : {"Left", "Right"})
        actuators.push_back({new CountingThruster(name, visited), sf::Actuator::DefaultDeleter});

    ocean->EnableVelocityFields();
    for(int i = 0; i < MAX_OCEAN_CURRENTS + 2; ++i)
        ocean->AddVelocityField(std::make_unique<CountingCurrent>(rendered));

    ocean->GetVelocityField(0)->SetEnabled(false);
    ocean->Render(actuators);
    if(rendered != MAX_OCEAN_CURRENTS || visited != 0 ||
       ocean->GetFluidVelocity(sf::V0()).x() != MAX_OCEAN_CURRENTS + 1)
        return 1;

    rendered = 0;
    ocean->GetVelocityField(1)->SetEnabled(false);
    ocean->GetVelocityField(2)->SetEnabled(false);
    ocean->Render(actuators);
    if(rendered != MAX_OCEAN_CURRENTS - 1 || visited != 1)
        return 2;

    rendered = visited = 0;
    ocean->DisableVelocityFields();
    ocean->Render(actuators);
    return rendered == 0 && visited == 2 ? 0 : 3;
}
