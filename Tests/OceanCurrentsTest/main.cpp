#include <core/ConsoleSimulationApp.h>
#include <core/SimulationManager.h>
#include <entities/forcefields/Ocean.h>
#include <entities/forcefields/Uniform.h>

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

int main()
{
    int rendered = 0;
    sf::ConsoleSimulationApp app("OceanCurrentsTest", "./", std::make_unique<TestManager>());
    app.GetSimulationManager()->RestartScenario();
    auto* ocean = app.GetSimulationManager()->GetOcean();
    ocean->EnableVelocityFields();
    for(int i = 0; i < MAX_OCEAN_CURRENTS + 2; ++i)
        ocean->AddVelocityField(std::make_unique<CountingCurrent>(rendered));

    ocean->GetVelocityField(0)->SetEnabled(false);
    ocean->Render();
    if(rendered != MAX_OCEAN_CURRENTS ||
       ocean->GetFluidVelocity(sf::V0()).x() != MAX_OCEAN_CURRENTS + 1)
        return 1;

    rendered = 0;
    ocean->GetVelocityField(1)->SetEnabled(false);
    ocean->GetVelocityField(2)->SetEnabled(false);
    ocean->Render();
    return rendered == MAX_OCEAN_CURRENTS - 1 ? 0 : 2;
}
