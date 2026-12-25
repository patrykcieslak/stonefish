// Headless physics scenes for the functions presented in
// "Stonefish: Supporting Machine Learning Research in Marine Robotics" (ICRA 2025).
// Usage: physics_checks <thrusters|bodies|bodies_every_step|drag|tether> <output directory>
//        physics_checks comms <output directory> <water type 0-1> <console|graphical>
// Only writes raw simulator output (CSV); evaluate.py compares it with theory.

#include <core/ConsoleSimulationApp.h>
#include <core/FeatherstoneRobot.h>
#include <core/GraphicalSimulationApp.h>
#include <core/SimulationManager.h>
#include <actuators/Thruster.h>
#include <comms/AcousticModem.h>
#include <comms/OpticalModem.h>
#include <entities/FeatherstoneEntity.h>
#include <entities/forcefields/Ocean.h>
#include <entities/forcefields/Pipe.h>
#include <entities/forcefields/Uniform.h>
#include <entities/solids/Box.h>
#include <entities/solids/Sphere.h>
#include <entities/statics/Obstacle.h>
#include <joints/FixedJoint.h>
#include <joints/SphericalJoint.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>
#include <string>
#include <vector>

using sf::Scalar;
using sf::Transform;
using sf::Vector3;

namespace
{
constexpr Scalar STEPS = 1000.0;
constexpr Scalar DT = 1.0 / STEPS;

class Manager : public sf::SimulationManager
{
public:
    explicit Manager(std::function<void(Manager&)> build)
        : SimulationManager(STEPS, sf::Solver::SI, sf::CollisionFilter::EXCLUSIVE), build_(std::move(build))
    {
    }
    void BuildScenario() override { build_(*this); }

private:
    std::function<void(Manager&)> build_;
};

// One physics step per loop, without waiting for the wall clock
class App : public sf::ConsoleSimulationApp
{
public:
    App(std::unique_ptr<sf::SimulationManager> sim, long steps, std::function<void(long)> hook)
        : ConsoleSimulationApp("Physics checks", "", std::move(sim)), steps_(steps), hook_(std::move(hook))
    {
        SetMaxPhysicsThreads(1);
    }

protected:
    void LoopInternal() override
    {
        hook_(count_);
        if(count_++ >= steps_)
            Quit();
        else
            StepSimulation();
    }

private:
    long steps_;
    long count_ {0};
    std::function<void(long)> hook_;
};

// The same without drawing, but with an OpenGL context: the water type is only stored in graphical mode
class GraphicalApp : public sf::GraphicalSimulationApp
{
public:
    GraphicalApp(std::unique_ptr<sf::SimulationManager> sim, long steps, std::function<void(long)> hook, std::function<void()> finish)
        : GraphicalSimulationApp("Physics checks", "", sf::RenderSettings(), sf::HelperSettings(), std::move(sim)),
          steps_(steps), hook_(std::move(hook)), finish_(std::move(finish))
    {
        SetMaxPhysicsThreads(1);
    }

protected:
    void LoopInternal() override
    {
        hook_(count_);
        if(count_++ < steps_)
        {
            StepSimulation();
            return;
        }
        finish_();
        std::fflush(nullptr);
        std::_Exit(0); // the normal shutdown crashes at present (issue #99, PR #102)
    }

private:
    long steps_;
    long count_ {0};
    std::function<void(long)> hook_;
    std::function<void()> finish_;
};

void Materials(Manager& m)
{
    m.CreateMaterial("Steel", 7800.0, 0.1);
    m.CreateMaterial("Heavy", 1100.0, 0.1);
    m.CreateMaterial("Tether", 1500.0, 0.1);
    m.CreateMaterial("Neutral", 1000.0, 0.1);
    m.CreateMaterial("Wood", 600.0, 0.1);
}

sf::PhysicsSettings Physics(sf::PhysicsMode mode, bool collisions = false)
{
    sf::PhysicsSettings phy;
    phy.mode = mode;
    phy.collisions = collisions;
    phy.buoyancy = true;
    return phy;
}

Transform At(Scalar x, Scalar y, Scalar z, const sf::Quaternion& q = sf::IQ())
{
    return Transform(q, Vector3(x, y, z));
}

// ---------------------------------------------------------------- thrusters
std::unique_ptr<sf::RotorDynamics> MakeRotor(int i)
{
    switch(i)
    {
        case 0: return std::make_unique<sf::ZeroOrder>();
        case 1: return std::make_unique<sf::FirstOrder>(0.5);
        case 2: return std::make_unique<sf::Yoerger>(0.1, 0.5);
        case 3: return std::make_unique<sf::Bessa>(1.0, 0.5, 0.05, 10.0, 0.5);
        default: return std::make_unique<sf::MechanicalPI>(1.0, 8.0, 5.0, 10.0);
    }
}

std::unique_ptr<sf::ThrustModel> MakeThrust(int i, bool right)
{
    switch(i)
    {
        case 0: return std::make_unique<sf::QuadraticThrust>(0.02, 0.02);
        case 1: return std::make_unique<sf::DeadbandThrust>(0.02, 0.012, -50.0, 80.0);
        case 2:
            return std::make_unique<sf::InterpolatedThrust>(std::vector<Scalar> {-100.0, -20.0, 0.0, 20.0, 100.0},
                                                           std::vector<Scalar> {-7.0, -1.0, 0.0, 2.0, 10.0});
        default: return std::make_unique<sf::FDThrust>(0.88, 0.48, 0.05, 0.18, right, 1000.0);
    }
}

int Thrusters(const std::string& out)
{
    std::vector<sf::Thruster*> all;
    std::vector<int> rotors;
    auto build = [&](Manager& m)
    {
        Materials(m);
        m.EnableOcean(0.0);
        m.GetOcean()->AddVelocityField(std::make_unique<sf::Uniform>(Vector3(-0.4, 0.0, 0.0)));
        m.GetOcean()->EnableVelocityFields();
        auto robot = std::make_unique<sf::FeatherstoneRobot>("Frame", true);
        robot->DefineLinks(std::make_unique<sf::Box>("Base", Physics(sf::PhysicsMode::SUBMERGED), Vector3(1, 1, 1), sf::I4(), "Steel", ""));
        robot->BuildKinematicStructure();
        for(int r = 0; r < 5; ++r)
            for(int t = 0; t < 5; ++t) // t == 4: fluid dynamics model, left-handed propeller
            {
                const std::string name = "T" + std::to_string(r) + std::to_string(t);
                auto prop = std::make_unique<sf::Sphere>(name + "Prop", Physics(sf::PhysicsMode::SUBMERGED), 0.05, sf::I4(), "Steel", "");
                auto thr = std::make_unique<sf::Thruster>(name, std::move(prop), MakeRotor(r), MakeThrust(t, t != 4), 0.18, t != 4, 1000.0, false, false);
                all.push_back(thr.get());
                rotors.push_back(r);
                robot->AddLinkActuator(std::move(thr), "Base", sf::I4());
            }
        m.AddRobot(std::move(robot), At(0, 0, 10));
    };
    // Set points: rad/s, rad/s, Nm, V, rad/s
    const double level[5] = {60.0, 60.0, 400.0, 12.0, 60.0};
    FILE* f = std::fopen((out + "/thrusters.csv").c_str(), "w");
    if(f == nullptr) return 1;
    std::fprintf(f, "step,rotor,thrust_model,setpoint,omega,thrust,torque\n");
    App app(std::make_unique<Manager>(build), 8000, [&](long n)
    {
        const double sign = n < 4000 ? 1.0 : -0.7;
        for(size_t i = 0; i < all.size(); ++i)
        {
            const double sp = sign * level[rotors[i]];
            if(n > 0 && n % 10 == 0)
                std::fprintf(f, "%ld,%d,%d,%.6g,%.9g,%.9g,%.9g\n", n, rotors[i], int(i % 5), all[i]->GetSetpoint(), all[i]->GetOmega(), all[i]->GetThrust(), all[i]->GetTorque());
            all[i]->SetSetpoint(sp);
        }
    });
    app.Run(true, false, DT);
    std::fclose(f);
    return 0;
}

// ------------------------------------------------------------------- bodies
int Bodies(const std::string& out, bool everyStep)
{
    std::vector<sf::SolidEntity*> all;
    std::vector<std::string> names;
    auto add = [&](Manager& m, std::unique_ptr<sf::SolidEntity> s, const std::string& name, const Transform& pose, Scalar cd, Scalar cf)
    {
        s->SetHydrodynamicCoefficients(Vector3(cd, cd, cd), Vector3(cf, cf, cf));
        all.push_back(s.get());
        names.push_back(name);
        m.AddSolidEntity(std::move(s), pose);
    };
    auto build = [&](Manager& m)
    {
        Materials(m);
        m.EnableOcean(0.0);
        if(everyStep) m.SetFluidDynamicsPrescaler(1); // default: fluid forces are updated at 50 Hz
        // Flow of 0.5 m/s along x only for y > 50 (uniform region) and in a pipe over one half of a long bar
        m.GetOcean()->AddVelocityField(std::make_unique<sf::Pipe>(Vector3(-30, 100, 30), Vector3(30, 100, 30), 40.0, 40.0, 0.5, 1e-3));
        m.GetOcean()->AddVelocityField(std::make_unique<sf::Pipe>(Vector3(-30, -101.2, 30), Vector3(30, -101.2, 30), 1.0, 1.0, 0.5, 1e-3));
        m.GetOcean()->EnableVelocityFields();
        const auto sub = Physics(sf::PhysicsMode::SUBMERGED);
        const Scalar a = std::atan(std::sqrt(2.0));
        add(m, std::make_unique<sf::Sphere>("SphereQ", sub, 0.1, sf::I4(), "Heavy", ""), "sphere_quadratic", At(0, 0, 5), 0.5, 0.0);
        add(m, std::make_unique<sf::Sphere>("SphereL", sub, 0.1, sf::I4(), "Heavy", ""), "sphere_quadratic_linear", At(2, 0, 5), 0.5, 0.002);
        add(m, std::make_unique<sf::Sphere>("SphereD", sub, 0.1, sf::I4(), "Heavy", ""), "sphere_diagonal", At(4, 0, 5, sf::Quaternion(Vector3(1, -1, 0).normalized(), a)), 0.5, 0.0);
        add(m, std::make_unique<sf::Box>("Raft", Physics(sf::PhysicsMode::FLOATING), Vector3(1.0, 1.0, 0.4), sf::I4(), "Wood", ""), "floating_box", At(8, 0, 0), 1.0, 0.05);
        add(m, std::make_unique<sf::Sphere>("Drifter", sub, 0.1, sf::I4(), "Neutral", ""), "drifter", At(-10, 100, 30), 1.0, 0.05);
        add(m, std::make_unique<sf::Box>("BarUniform", sub, Vector3(0.2, 4.0, 0.2), sf::I4(), "Neutral", ""), "bar_uniform", At(-10, 90, 30), 1.0, 0.001);
        add(m, std::make_unique<sf::Box>("BarHalf", sub, Vector3(0.2, 4.0, 0.2), sf::I4(), "Neutral", ""), "bar_half", At(-10, -100, 30), 1.0, 0.001);
    };
    FILE* f = std::fopen((out + (everyStep ? "/bodies_every_step.csv" : "/bodies.csv")).c_str(), "w");
    if(f == nullptr) return 1;
    std::fprintf(f, "step,body,x,y,z,vx,vy,vz,yaw,mass\n");
    App app(std::make_unique<Manager>(build), 40000, [&](long n)
    {
        if(n % 50 != 0) return;
        for(size_t i = 0; i < all.size(); ++i)
        {
            const Transform t = all[i]->GetCgTransform();
            const Vector3 p = t.getOrigin();
            const Vector3 v = all[i]->GetLinearVelocity();
            Scalar yaw, pitch, roll;
            t.getBasis().getEulerYPR(yaw, pitch, roll);
            std::fprintf(f, "%ld,%s,%.8g,%.8g,%.8g,%.8g,%.8g,%.8g,%.8g,%.8g\n", n, names[i].c_str(), p.x(), p.y(), p.z(), v.x(), v.y(), v.z(), yaw, all[i]->GetMass());
        }
    });
    app.Run(true, false, DT);
    std::fclose(f);
    return 0;
}

// --------------------------------------------------------------------- drag
// Terminal velocity of spheres with different weight in water and of cubes in air: how does the drag grow with the speed?
int Drag(const std::string& out)
{
    std::vector<sf::SolidEntity*> all;
    std::vector<std::string> names;
    auto build = [&](Manager& m)
    {
        m.EnableOcean(0.0);
        const double excess[3] = {47.78, 191.13, 764.53}; // [kg/m3], for 0.5, 1 and 2 m/s with Cd = 0.5
        for(int i = 0; i < 3; ++i)
        {
            const std::string name = "water" + std::to_string(i);
            m.CreateMaterial(name, 1000.0 + excess[i], 0.1);
            auto s = std::make_unique<sf::Sphere>(name, Physics(sf::PhysicsMode::SUBMERGED), 0.1, sf::I4(), name, "");
            s->SetHydrodynamicCoefficients(Vector3(0.5, 0.5, 0.5), Vector3(0, 0, 0));
            all.push_back(s.get());
            names.push_back(name);
            m.AddSolidEntity(std::move(s), At(2.0 * i, 0, 5));
        }
        const double density[2] = {5.0, 20.0}; // [kg/m3], cubes of 1 m
        for(int i = 0; i < 2; ++i)
        {
            const std::string name = "air" + std::to_string(i);
            m.CreateMaterial(name, density[i], 0.1);
            auto s = std::make_unique<sf::Box>(name, Physics(sf::PhysicsMode::AERODYNAMIC), Vector3(1, 1, 1), sf::I4(), name, "");
            all.push_back(s.get());
            names.push_back(name);
            m.AddSolidEntity(std::move(s), At(10.0 + 5.0 * i, 0, -9000));
        }
    };
    FILE* f = std::fopen((out + "/drag.csv").c_str(), "w");
    if(f == nullptr) return 1;
    std::fprintf(f, "step,body,mass,z,vz\n");
    App app(std::make_unique<Manager>(build), 70000, [&](long n)
    {
        if(n % 1000 != 0) return;
        for(size_t i = 0; i < all.size(); ++i)
            std::fprintf(f, "%ld,%s,%.8g,%.8g,%.8g\n", n, names[i].c_str(), all[i]->GetMass(), all[i]->GetCgTransform().getOrigin().z(), all[i]->GetLinearVelocity().z());
    });
    app.Run(true, false, DT);
    std::fclose(f);
    return 0;
}

// -------------------------------------------------------------------- comms
struct Link
{
    std::string kind, name;
    double distance;
    sf::Comm* tx;
    sf::Comm* rx;
    long received {-1};
    long count {0};
    long wrong {0};
    long bytes {0};
};

int Comms(const std::string& out, double waterType, bool graphical)
{
    std::vector<Link> links;
    int id = 1;
    const sf::Quaternion toRight(0, M_PI_2, 0);  // z axis of the device along +x
    const sf::Quaternion toLeft(0, -M_PI_2, 0);  // z axis of the device along -x
    auto acoustic = [&](Manager& m, const std::string& name, double d, double y, double fov, bool wall)
    {
        auto a = std::make_unique<sf::AcousticModem>("A" + name, id, 0.0, fov, 1000.0);
        auto b = std::make_unique<sf::AcousticModem>("B" + name, id + 1, 0.0, fov, 1000.0);
        a->Connect(id + 1);
        b->Connect(id);
        id += 2;
        a->AttachToWorld(At(0, y, 20));
        b->AttachToWorld(At(d, y, 20));
        links.push_back({"acoustic", name, d, a.get(), b.get()});
        m.AddComm(std::move(a));
        m.AddComm(std::move(b));
        if(wall)
            m.AddStaticEntity(std::make_unique<sf::Obstacle>("Wall" + name, Vector3(1, 6, 6), sf::I4(), "Steel", ""), At(d / 2, y, 20));
    };
    int oid = 1;
    auto optical = [&](Manager& m, const std::string& name, double d, double y, const sf::Quaternion& qtx, const sf::Quaternion& qrx, bool wall)
    {
        auto a = std::make_unique<sf::OpticalModem>("OA" + name, oid, 60.0, 50.0, 0.0);
        auto b = std::make_unique<sf::OpticalModem>("OB" + name, oid + 1, 60.0, 50.0, 0.0);
        a->Connect(oid + 1);
        b->Connect(oid);
        oid += 2;
        a->AttachToWorld(At(0, y, 20, qtx));
        b->AttachToWorld(At(d, y, 20, qrx));
        links.push_back({"optical", name, d, a.get(), b.get()});
        m.AddComm(std::move(a));
        m.AddComm(std::move(b));
        if(wall)
            m.AddStaticEntity(std::make_unique<sf::Obstacle>("OWall" + name, Vector3(1, 6, 6), sf::I4(), "Steel", ""), At(d / 2, y, 20));
    };
    auto build = [&](Manager& m)
    {
        Materials(m);
        m.EnableOcean(0.0);
        m.GetOcean()->SetWaterType(waterType);
        acoustic(m, "d100", 100.0, 0, 220.0, false);
        acoustic(m, "d500", 500.0, 20, 220.0, false);
        acoustic(m, "d900", 900.0, 40, 220.0, false);
        acoustic(m, "too_far", 1100.0, 60, 220.0, false);
        acoustic(m, "wall", 100.0, 80, 220.0, true);
        acoustic(m, "outside_fov", 100.0, 100, 120.0, false); // devices look up, half angle 60 deg
        optical(m, "d10", 10.0, 200, toRight, toLeft, false);
        optical(m, "d40", 40.0, 220, toRight, toLeft, false);
        optical(m, "d47", 47.0, 240, toRight, toLeft, false);
        optical(m, "too_far", 55.0, 260, toRight, toLeft, false);
        optical(m, "wall", 10.0, 280, toRight, toLeft, true);
        optical(m, "inside_fov", 10.0, 300, toRight, sf::Quaternion(0, -M_PI_2 + btRadians(25.0), 0), false);
        optical(m, "receiver_35deg", 10.0, 320, toRight, sf::Quaternion(0, -M_PI_2 + btRadians(35.0), 0), false);
        optical(m, "receiver_away", 10.0, 340, toRight, toRight, false);
        optical(m, "sender_away", 10.0, 360, toLeft, toLeft, false);
    };
    const std::vector<uint8_t> payload(1000, 0x5A);
    const long sendAt = 10;
    char name[64];
    std::snprintf(name, sizeof(name), "/comms_%s_%.1f.csv", graphical ? "graphical" : "console", waterType);
    FILE* f = std::fopen((out + name).c_str(), "w");
    if(f == nullptr) return 1;
    std::fprintf(f, "kind,name,water_type,distance,sent,messages,delay_steps,quality,bytes,wrong_bytes\n");
    std::vector<double> quality;
    auto step = [&](long n)
    {
        for(auto& l : links)
        {
            if(l.kind == "acoustic" ? n == sendAt : (n >= sendAt && n < sendAt + 20))
                l.tx->SendMessage(payload);
            while(l.rx->GetRxBufferCount() > 0)
            {
                auto msg = l.rx->ReadMessage();
                if(l.received < 0) l.received = n - sendAt;
                ++l.count;
                for(size_t i = 0; i < msg->data.size(); ++i)
                    l.wrong += msg->data[i] != payload[i];
                l.bytes += long(msg->data.size());
            }
        }
        if(n == 1000)
            for(auto& l : links)
                quality.push_back(l.kind == "optical" ? static_cast<sf::OpticalModem*>(l.rx)->GetReceptionQuality() : 1.0);
    };
    auto finish = [&]()
    {
        for(size_t i = 0; i < links.size(); ++i)
            std::fprintf(f, "%s,%s,%.3f,%.1f,%d,%ld,%ld,%.8f,%ld,%ld\n", links[i].kind.c_str(), links[i].name.c_str(), waterType, links[i].distance,
                         links[i].kind == "acoustic" ? 1 : 20, links[i].count, links[i].received, quality[i], links[i].bytes, links[i].wrong);
        std::fclose(f);
    };
    if(graphical)
    {
        GraphicalApp app(std::make_unique<Manager>(build), 2000, step, finish);
        app.Run(true, false, DT);
        return 0;
    }
    App app(std::make_unique<Manager>(build), 2000, step);
    app.Run(true, false, DT);
    finish();
    return 0;
}

// ------------------------------------------------------------------- tether
constexpr int N_SPHERES = 20;
constexpr Scalar SPACING = 0.2;
constexpr Scalar RADIUS = 0.03;

// slope: start as a "V" (first half down, second half up) instead of a straight line
sf::FeatherstoneEntity* AddTether(Manager& m, const std::string& name, const Transform& pose, Scalar slope)
{
    // Chain of N spheres, each joined to the previous one with a damped revolute joint (Sec. V-B)
    const auto sub = Physics(sf::PhysicsMode::SUBMERGED);
    auto robot = std::make_unique<sf::FeatherstoneRobot>(name, true);
    std::vector<std::unique_ptr<sf::SolidEntity>> spheres;
    for(int i = 0; i < N_SPHERES; ++i)
    {
        spheres.push_back(std::make_unique<sf::Sphere>(name + std::to_string(i), sub, RADIUS, At(SPACING, 0, 0), "Tether", ""));
        spheres.back()->SetHydrodynamicCoefficients(Vector3(1, 1, 1), Vector3(0, 0, 0));
    }
    robot->DefineLinks(std::make_unique<sf::Sphere>(name + "Anchor", sub, RADIUS, sf::I4(), "Tether", ""), std::move(spheres), false);
    for(int i = 0; i < N_SPHERES; ++i)
    {
        const Scalar pitch = i == 0 ? -slope : (i == N_SPHERES / 2 ? 2 * slope : 0);
        robot->DefineRevoluteJoint("Joint" + std::to_string(i), name + (i == 0 ? "Anchor" : std::to_string(i - 1)), name + std::to_string(i),
                                   At(i == 0 ? 0 : SPACING, 0, 0, sf::Quaternion(0, pitch, 0)), Vector3(0, 1, 0), std::make_pair(Scalar(1), Scalar(-1)), 0.05);
    }
    robot->BuildKinematicStructure();
    sf::FeatherstoneEntity* fe = robot->GetDynamics();
    m.AddRobot(std::move(robot), pose);
    return fe;
}

int Tether(const std::string& out)
{
    sf::FeatherstoneEntity* hanging = nullptr;
    sf::FeatherstoneEntity* closed = nullptr;
    sf::SolidEntity* boat = nullptr;
    auto build = [&](Manager& m)
    {
        Materials(m);
        m.EnableOcean(0.0);
        m.GetOcean()->AddVelocityField(std::make_unique<sf::Pipe>(Vector3(-50, 100, 20), Vector3(50, 100, 20), 40.0, 40.0, 0.3, 1e-3));
        m.GetOcean()->EnableVelocityFields();
        hanging = AddTether(m, "TetherCurrent", At(0, 100, 20), 0);
        closed = AddTether(m, "TetherClosed", At(0, 0, 20), M_PI_4);
        // The far end is held by a fixed body at 71 % of the length
        const Scalar span = N_SPHERES * SPACING * std::cos(M_PI_4);
        auto body = std::make_unique<sf::Box>("Boat", Physics(sf::PhysicsMode::SURFACE), Vector3(0.05, 0.05, 0.05), sf::I4(), "Steel", ""); // small, so that the tether does not touch it
        boat = body.get();
        m.AddSolidEntity(std::move(body), At(span, 0, 20));
        m.AddJoint(std::make_unique<sf::FixedJoint>("BoatFixed", boat));
        m.AddJoint(std::make_unique<sf::SphericalJoint>("TetherEnd", boat, closed, N_SPHERES - 1, Vector3(span, 0, 20), false));
    };
    FILE* f = std::fopen((out + "/tether.csv").c_str(), "w");
    if(f == nullptr) return 1;
    std::fprintf(f, "step,tether,index,x,y,z,mass,volume\n");
    App app(std::make_unique<Manager>(build), 60000, [&](long n)
    {
        if(n % 2000 != 0) return;
        int k = 0;
        for(auto* fe : {hanging, closed})
        {
            for(size_t i = 0; i < fe->GetNumOfLinks(); ++i)
            {
                const Vector3 p = fe->GetLinkTransform(i).getOrigin();
                const auto& link = fe->GetLink(i);
                std::fprintf(f, "%ld,%s,%zu,%.8g,%.8g,%.8g,%.8g,%.8g\n", n, k == 0 ? "current" : "closed", i, p.x(), p.y(), p.z(), link.solid->GetMass(), link.solid->GetVolume());
            }
            ++k;
        }
    });
    app.Run(true, false, DT);
    std::fclose(f);
    return 0;
}
} // namespace

int main(int argc, char** argv)
{
    if(argc < 3)
    {
        std::fprintf(stderr, "usage: %s <thrusters|bodies|bodies_every_step|drag|comms|tether> <output directory> [water type] [console|graphical]\n", argv[0]);
        return 2;
    }
    const std::string mode = argv[1];
    const std::string out = argv[2];
    if(mode == "thrusters") return Thrusters(out);
    if(mode == "bodies") return Bodies(out, false);
    if(mode == "bodies_every_step") return Bodies(out, true);
    if(mode == "comms") return Comms(out, argc > 3 ? std::stod(argv[3]) : 0.0, argc > 4 && std::string(argv[4]) == "graphical");
    if(mode == "drag") return Drag(out);
    if(mode == "tether") return Tether(out);
    return 2;
}
