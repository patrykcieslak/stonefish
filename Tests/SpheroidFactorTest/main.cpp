#include <core/ConsoleSimulationApp.h>
#include <core/SimulationManager.h>
#include <entities/solids/Box.h>
#include <cmath>
#include <cstdio>

struct Manager : sf::SimulationManager
{
    void BuildScenario() override { CreateMaterial("Solid", 1000, 0.5); }
};

struct Probe : sf::Box
{
    using Box::Box;
    using SolidEntity::LambKFactor;
};

int main()
{
    sf::ConsoleSimulationApp app("SpheroidFactorTest", "./", std::make_unique<Manager>());
    app.GetSimulationManager()->RestartScenario();
    Probe body("Probe", sf::PhysicsSettings{}, sf::Vector3(1,1,1), sf::I4(), "Solid", "");
    // Independent quadrature of the axial ellipsoid integral with t = a / sqrt(a^2 + s).
    for(double ratio : {1.0, 0.5, 0.99999, 1.00001, 2.0, 5.0, 10.0})
    {
        double sum = 0;
        constexpr int n = 100000;
        for(int i = 0; i < n; ++i)
        {
            const double t = (i + 0.5) / n;
            sum += t*t / (ratio*ratio * (1 - t*t) + t*t);
        }
        const double expected = sum / (n - sum);
        for(double scale : {0.01, 1.0, 10.0})
        {
            const double k = body.LambKFactor(ratio * scale, scale);
            if(!std::isfinite(k) || std::abs(k - expected) > 1e-7)
            {
                std::fprintf(stderr, "a/b=%g scale=%g: got %.12g, expected %.12g\n", ratio, scale, k, expected);
                return 1;
            }
        }
    }
    return 0;
}
