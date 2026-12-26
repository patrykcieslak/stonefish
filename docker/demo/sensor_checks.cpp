// Headless rendering scenes for the vision sensors presented in
// "Stonefish: Supporting Machine Learning Research in Marine Robotics" (ICRA 2025).
// Usage: sensor_checks <ideal|thermal|sonar|authors> <output directory> [frames]
// "authors" is the scene of Tests/CameraTest (canyon, or boat and human when built with TEST_THERMAL_CAMERA).
// Physics and rendering run in lock step in one thread, so each image belongs to one known pose.
// Only writes raw sensor output; evaluate.py compares it with its own ray casting and models.

#include "CameraTestManager.h"

#include <core/GraphicalSimulationApp.h>
#include <core/SimulationManager.h>
#include <entities/AnimatedEntity.h>
#include <entities/animation/ManualTrajectory.h>
#include <entities/forcefields/Atmosphere.h>
#include <entities/statics/Obstacle.h>
#include <entities/statics/Plane.h>
#include <graphics/OpenGLPipeline.h>
#include <graphics/OpenGLState.h>
#include <sensors/vision/ColorCamera.h>
#include <sensors/vision/DepthCamera.h>
#include <sensors/vision/EventBasedCamera.h>
#include <sensors/vision/FLS.h>
#include <sensors/vision/OpticalFlowCamera.h>
#include <sensors/vision/SegmentationCamera.h>
#include <sensors/vision/ThermalCamera.h>
#include <utils/SystemUtil.hpp>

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
constexpr Scalar FRAME_DT = 0.02;
constexpr int W = 320;
constexpr int H = 240;

std::string outDir;
long frame = 0; // number of the image that is being rendered
FILE* poses = nullptr;

void Save(const std::string& name, const void* data, size_t bytes, long index)
{
    char number[32];
    std::snprintf(number, sizeof(number), "_%04ld.raw", index);
    FILE* f = std::fopen((outDir + "/" + name + number).c_str(), "wb");
    if(f == nullptr) return;
    std::fwrite(data, 1, bytes, f);
    std::fclose(f);
}

class Manager : public sf::SimulationManager
{
public:
    explicit Manager(std::function<void(Manager&)> build)
        : SimulationManager(200.0, sf::Solver::SI, sf::CollisionFilter::EXCLUSIVE), build_(std::move(build))
    {
    }
    void BuildScenario() override { build_(*this); }

private:
    std::function<void(Manager&)> build_;
};

class App : public sf::GraphicalSimulationApp
{
public:
    App(sf::RenderSettings s, std::unique_ptr<sf::SimulationManager> sim, long frames, std::function<void(long)> before, std::function<void()> ready)
        : GraphicalSimulationApp("Sensor checks", std::string(DATA_DIR_PATH), s, sf::HelperSettings(), std::move(sim)),
          frames_(frames), before_(std::move(before)), ready_(std::move(ready))
    {
        SetMaxPhysicsThreads(1);
    }

    void SaveScreen(long index)
    {
        std::vector<GLubyte> image(size_t(GetWindowWidth()) * GetWindowHeight() * 3);
        GLint last;
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &last);
        glBindTexture(GL_TEXTURE_2D, GetGlPipeline()->GetScreenTexture());
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glGetTexImage(GL_TEXTURE_2D, 0, GL_RGB, GL_UNSIGNED_BYTE, image.data());
        glPixelStorei(GL_PACK_ALIGNMENT, 4);
        glBindTexture(GL_TEXTURE_2D, last);
        Save("screen", image.data(), image.size(), index);
    }

    long screenEvery {0};

protected:
    void LoopInternal() override
    {
        if(frame == 0)
        {
            HideHUD();
            if(ready_) ready_();
        }
        if(frame >= frames_)
        {
            // All files are closed. The normal shutdown crashes at present (issue #99, PR #102),
            // so leave without running the destructors.
            std::fclose(poses);
            std::fflush(nullptr);
            std::_Exit(0);
        }
        before_(frame);
        StepSimulation();
        GraphicalSimulationApp::LoopInternal();
        if(screenEvery > 0 && frame % screenEvery == 0) SaveScreen(frame);
        ++frame;
    }

private:
    long frames_;
    std::function<void(long)> before_;
    std::function<void()> ready_;
};

// Data of image k arrive at the start of rendering of image k+1
long ImageIndex() { return frame - 1; }

void WritePose(const char* name, const Transform& t, const Vector3& v, const Vector3& w)
{
    const sf::Matrix3& r = t.getBasis();
    std::fprintf(poses, "%ld,%s,%.9g", frame, name, sf::SimulationApp::GetApp()->GetSimulationManager()->GetSimulationTime() + FRAME_DT);
    const Vector3& p = t.getOrigin();
    std::fprintf(poses, ",%.9g,%.9g,%.9g", p.x(), p.y(), p.z());
    for(int i = 0; i < 3; ++i)
        for(int j = 0; j < 3; ++j)
            std::fprintf(poses, ",%.9g", r[i][j]);
    std::fprintf(poses, ",%.9g,%.9g,%.9g,%.9g,%.9g,%.9g\n", v.x(), v.y(), v.z(), w.x(), w.y(), w.z());
}

// Copies all textures of one size and format that exist in the GL context. Used only to read the log-luminance
// image inside the event camera: this is the input of the event generator and has no accessor.
void SaveTextures(const std::string& name, int width, int height, GLint format, GLenum layout, int channels)
{
    GLint last, lastBuffer;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &last);
    glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &lastBuffer); // bound while the sensor calls its data handler
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    int n = 0;
    std::vector<GLfloat> data(size_t(width) * height * channels);
    for(GLuint id = 1; id < 4096; ++id)
    {
        if(glIsTexture(id) != GL_TRUE) continue;
        while(glGetError() != GL_NO_ERROR) {}
        glBindTexture(GL_TEXTURE_2D, id);
        if(glGetError() != GL_NO_ERROR) continue; // other texture type
        GLint w = 0, h = 0, f = 0;
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &w);
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &h);
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_INTERNAL_FORMAT, &f);
        if(w != width || h != height || f != format) continue;
        glMemoryBarrier(GL_ALL_BARRIER_BITS);
        glGetTexImage(GL_TEXTURE_2D, 0, layout, GL_FLOAT, data.data());
        Save(name + std::to_string(n++), data.data(), data.size() * sizeof(GLfloat), ImageIndex());
    }
    glBindTexture(GL_TEXTURE_2D, last);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, lastBuffer);
}

sf::RenderSettings Settings(int w, int h, bool ocean)
{
    sf::RenderSettings s;
    s.windowW = w;
    s.windowH = h;
    s.shadows = sf::RenderQuality::LOW;
    s.ao = sf::RenderQuality::DISABLED;
    s.atmosphere = sf::RenderQuality::LOW;
    s.ocean = ocean ? sf::RenderQuality::LOW : sf::RenderQuality::DISABLED;
    s.aa = sf::RenderQuality::DISABLED;
    s.ssr = sf::RenderQuality::DISABLED;
    s.verticalSync = false;
    return s;
}

// Camera frame: x right, y down, z forward. Body frame of the rig: x forward, y right, z down (NED).
Transform CameraMount(const Vector3& offset = Vector3(0, 0, 0))
{
    return Transform(sf::Matrix3(0, 0, 1, 1, 0, 0, 0, 1, 0), offset);
}

template <class Camera>
void Record(Camera* cam, const std::string& name, size_t bytes)
{
    cam->InstallNewDataHandler([name, bytes](Camera* c) { Save(name, c->GetImageDataPointer(), bytes, ImageIndex()); });
}

void RecordEvents(sf::EventBasedCamera* cam, const std::string& name, int width, int height, bool internals)
{
    cam->InstallNewDataHandler([=](sf::EventBasedCamera* c)
    {
        Save(name, c->GetImageDataPointer(), size_t(c->GetLastEventCount()) * 2 * sizeof(GLint), ImageIndex());
        if(internals)
        {
            SaveTextures(name + "_r32f", width, height, GL_R32F, GL_RED, 1);
            SaveTextures(name + "_rgba", width, height, GL_RGBA32F, GL_RGBA, 4);
        }
    });
}

// ------------------------------------------------------------------- ideal
int Ideal(long frames)
{
    sf::ManualTrajectory* rig = nullptr;
    sf::ManualTrajectory* mover = nullptr;
    auto build = [&](Manager& m)
    {
        m.GetAtmosphere()->SetSunPosition(60.0, 50.0);
        m.CreateMaterial("Steel", 7800.0, 0.1);
        m.CreateLook("Floor", sf::Color::Gray(1.f), 0.8f, 0.f, 0.f, sf::GetShaderPath() + "grid.png");
        m.CreateLook("Red", sf::Color::RGB(0.8f, 0.1f, 0.1f), 0.6f);
        m.CreateLook("White", sf::Color::Gray(0.9f), 0.6f);
        m.CreateLook("Dark", sf::Color::Gray(0.05f), 0.6f);
        m.AddStaticEntity(std::make_unique<sf::Plane>("Floor", 200.f, "Steel", "Floor"), Transform(sf::IQ(), Vector3(0, 0, 1.5)));
        m.AddStaticEntity(std::make_unique<sf::Obstacle>("Sphere", 0.7, sf::I4(), "Steel", "Red"), Transform(sf::IQ(), Vector3(6, -2, 0.5)));
        m.AddStaticEntity(std::make_unique<sf::Obstacle>("Box", Vector3(1.0, 1.4, 1.2), sf::I4(), "Steel", "White"), Transform(sf::Quaternion(0.5, 0, 0), Vector3(7, 1.5, 0.6)));

        auto moverTraj = std::make_unique<sf::ManualTrajectory>();
        mover = moverTraj.get();
        mover->SetTransform(Transform(sf::IQ(), Vector3(5, 0, -0.6)));
        m.AddAnimatedEntity(std::make_unique<sf::AnimatedEntity>("Mover", std::move(moverTraj), Vector3(0.6, 0.6, 0.6), sf::I4(), "Steel", "Dark", false));

        auto rigTraj = std::make_unique<sf::ManualTrajectory>();
        rig = rigTraj.get();
        sf::AnimatedEntity* body = m.AddAnimatedEntity(std::make_unique<sf::AnimatedEntity>("Rig", std::move(rigTraj)));

        auto color = std::make_unique<sf::ColorCamera>("Color", W, H, 80.0);
        Record(color.get(), "color", W * H * 3);
        color->AttachToSolid(body, CameraMount());
        m.AddSensor(std::move(color));
        auto depth = std::make_unique<sf::DepthCamera>("Depth", W, H, 80.0, 0.2, 50.0);
        Record(depth.get(), "depth", W * H * 4);
        depth->AttachToSolid(body, CameraMount());
        m.AddSensor(std::move(depth));
        auto seg = std::make_unique<sf::SegmentationCamera>("Seg", W, H, 80.0);
        Record(seg.get(), "seg", W * H * 2);
        seg->AttachToSolid(body, CameraMount());
        m.AddSensor(std::move(seg));
        auto flow = std::make_unique<sf::OpticalFlowCamera>("Flow", W, H, 80.0);
        Record(flow.get(), "flow", W * H * 8);
        flow->AttachToSolid(body, CameraMount());
        m.AddSensor(std::move(flow));
        // Probe: the same camera 1 m in front of the centre of the vehicle
        auto offset = std::make_unique<sf::OpticalFlowCamera>("FlowOffset", W, H, 80.0);
        Record(offset.get(), "flow_offset", W * H * 8);
        offset->AttachToSolid(body, CameraMount(Vector3(1, 0, 0)));
        m.AddSensor(std::move(offset));
        // Refractory period: 1 us (never active here) and 5 ms (a quarter of the time between images)
        auto ebc = std::make_unique<sf::EventBasedCamera>("Events", 160, 120, 80.0, 0.1f, 0.15f, 1000);
        ebc->SetNoise(0.f, 0.f);
        RecordEvents(ebc.get(), "events", 160, 120, true);
        ebc->AttachToSolid(body, CameraMount());
        m.AddSensor(std::move(ebc));
        auto slow = std::make_unique<sf::EventBasedCamera>("EventsSlow", 176, 128, 80.0, 0.1f, 0.15f, 5000000);
        slow->SetNoise(0.f, 0.f);
        RecordEvents(slow.get(), "events_slow", 176, 128, true);
        slow->AttachToSolid(body, CameraMount());
        m.AddSensor(std::move(slow));
    };
    // Motion: images 0-9 camera translation, 10-19 camera rotation, 20-29 only the object moves, then all together
    Transform cam(sf::IQ(), Vector3(0, 0, 0));
    Transform obj(sf::IQ(), Vector3(5, 0, -0.6));
    auto advance = [](const Transform& t, const Vector3& v, const Vector3& w)
    {
        Transform next = t;
        next.setOrigin(t.getOrigin() + v * FRAME_DT);
        if(w.norm() > 0)
            next.setRotation(sf::Quaternion(w.normalized(), w.norm() * FRAME_DT) * t.getRotation());
        return next;
    };
    App app(Settings(640, 480, false), std::make_unique<Manager>(build), frames, [&](long n)
    {
        Vector3 v(0, 0, 0), w(0, 0, 0), vo(0, 0, 0), wo(0, 0, 0);
        const long phase = n / 10;
        if(phase == 0 || phase >= 3) v = Vector3(0.8, 0.5, -0.2);
        if(phase == 1 || phase >= 3) w = Vector3(0.1, -0.15, 0.4);
        if(phase >= 2) { vo = Vector3(0.2, 0.7, 0.1); wo = Vector3(0, 0.3, 0.9); }
        cam = advance(cam, v, w);
        obj = advance(obj, vo, wo);
        rig->SetTransform(cam);
        rig->SetLinearVelocity(v);
        rig->SetAngularVelocity(w);
        mover->SetTransform(obj);
        mover->SetLinearVelocity(vo);
        mover->SetAngularVelocity(wo);
        WritePose("rig", cam, v, w);
        WritePose("mover", obj, vo, wo);
    }, nullptr);
    app.Run(true, false, FRAME_DT);
    return 0;
}

// ----------------------------------------------------------------- thermal
int Thermal(long frames)
{
    auto build = [&](Manager& m)
    {
        m.GetAtmosphere()->SetSunPosition(180.0, 45.0);
        m.GetAtmosphere()->SetConditions(20.0, 101300.0, 0.7);
        m.CreateMaterial("Steel", 7800.0, 0.1);
        const auto fixed = std::make_pair(20.f, 20.f);
        m.CreateLook("Black", sf::Color::Gray(0.02f), 0.9f, 0.f, 0.f, "", "", "", fixed);
        m.CreateLook("Grey", sf::Color::Gray(0.5f), 0.9f, 0.f, 0.f, "", "", "", fixed);
        m.CreateLook("White", sf::Color::Gray(0.98f), 0.9f, 0.f, 0.f, "", "", "", fixed);
        m.CreateLook("Skin", sf::Color::Gray(0.5f), 0.9f, 0.f, 0.f, "", "", "", std::make_pair(36.6f, 36.6f));
        const char* looks[4] = {"Black", "Grey", "White", "Skin"};
        for(int i = 0; i < 4; ++i)
            m.AddStaticEntity(std::make_unique<sf::Obstacle>(std::string("Box") + looks[i], Vector3(1, 1, 1), sf::I4(), "Steel", looks[i]),
                              Transform(sf::IQ(), Vector3(6, -2.4 + 1.6 * i, 0)));
        const Transform front(CameraMount());
        const Transform up(sf::Matrix3(sf::Quaternion(0, 50.0 * M_PI / 180.0, 0)) * front.getBasis(), Vector3(0, 0, -5));
        const char* names[3] = {"thermal", "thermal_noise", "thermal_sky"};
        for(int i = 0; i < 3; ++i)
        {
            auto cam = std::make_unique<sf::ThermalCamera>(names[i], W, H, 80.0, -150.0, 100.0);
            cam->SetNoise(i == 1 ? 0.5f : 0.f);
            cam->SetDisplaySettings(sf::ColorMap::JET, 5.0, 50.0);
            Record(cam.get(), names[i], W * H * 4);
            cam->AttachToWorld(i == 2 ? up : front);
            m.AddSensor(std::move(cam));
        }
        auto color = std::make_unique<sf::ColorCamera>("Color", W, H, 80.0);
        Record(color.get(), "color", W * H * 3);
        color->AttachToWorld(front);
        m.AddSensor(std::move(color));
    };
    App app(Settings(640, 480, false), std::make_unique<Manager>(build), frames, [](long) {}, nullptr);
    app.Run(true, false, FRAME_DT);
    return 0;
}

// ------------------------------------------------------------------- sonar
int Sonar(long frames)
{
    auto build = [&](Manager& m)
    {
        m.EnableOcean(0.0);
        m.CreateMaterial("Steel", 7800.0, 0.8);
        // Range [m] and bearing [deg, positive to the right] of small spheres in the plane of the sonar
        const double target[5][2] = {{3.0, -40.0}, {5.0, -15.0}, {7.0, 0.0}, {8.0, 25.0}, {9.0, 50.0}};
        for(int i = 0; i < 5; ++i)
        {
            const double a = btRadians(target[i][1]);
            m.AddStaticEntity(std::make_unique<sf::Obstacle>("Target" + std::to_string(i), 0.1, sf::I4(), "Steel", ""),
                              Transform(sf::IQ(), Vector3(target[i][0] * std::cos(a), target[i][0] * std::sin(a), 10)));
        }
        for(int i = 0; i < 2; ++i)
        {
            const std::string name = i == 0 ? "fls" : "fls_noise";
            auto fls = std::make_unique<sf::FLS>(name, 256, 500, 120.0, 20.0, 0.5, 10.5, sf::SonarOutputFormat::F32, 10.0);
            fls->SetNoise(0.f, i == 0 ? 0.f : 0.05f);
            fls->SetGain(1.0);
            unsigned int nx, ny;
            fls->GetDisplayResolution(nx, ny);
            fls->InstallNewDataHandler([name, nx, ny](sf::FLS* s)
            {
                Save(name, s->GetImageDataPointer(), 256 * 500 * 4, ImageIndex());
                Save(name + "_display_" + std::to_string(nx) + "x" + std::to_string(ny), s->GetDisplayDataPointer(), size_t(nx) * ny * 3, ImageIndex());
            });
            fls->AttachToWorld(Transform(CameraMount().getBasis(), Vector3(0, 0, 10)));
            m.AddSensor(std::move(fls));
        }
    };
    App app(Settings(640, 480, true), std::make_unique<Manager>(build), frames, [](long) {}, nullptr);
    app.Run(true, false, FRAME_DT);
    return 0;
}

// ----------------------------------------------------------------- authors
int Authors(long frames)
{
    auto sim = std::make_unique<CameraTestManager>(100.0);
    CameraTestManager* m = sim.get();
    sf::RenderSettings s = Settings(1200, 900, true);
    s.shadows = sf::RenderQuality::MEDIUM;
    s.atmosphere = sf::RenderQuality::MEDIUM;
    s.ocean = sf::RenderQuality::MEDIUM;
    s.aa = sf::RenderQuality::MEDIUM;
    App app(s, std::move(sim), frames, [](long) {}, [&]
    {
        Record(static_cast<sf::ColorCamera*>(m->GetSensor("ColorCamera")), "color", 400 * 300 * 3);
        Record(static_cast<sf::SegmentationCamera*>(m->GetSensor("SegmentationCamera")), "seg", 400 * 300 * 2);
#ifdef TEST_THERMAL_CAMERA
        Record(static_cast<sf::ThermalCamera*>(m->GetSensor("ThermalCamera")), "thermal", 400 * 300 * 4);
#else
        Record(static_cast<sf::DepthCamera*>(m->GetSensor("DepthCamera")), "depth", 400 * 300 * 4);
        Record(static_cast<sf::OpticalFlowCamera*>(m->GetSensor("OpticalFlowCamera")), "flow", 400 * 300 * 8);
        RecordEvents(static_cast<sf::EventBasedCamera*>(m->GetSensor("EventBasedCamera")), "events", 400, 300, false);
#endif
    });
    app.screenEvery = 10;
    app.Run(true, false, 0.1);
    return 0;
}
} // namespace

int main(int argc, char** argv)
{
    if(argc < 3)
    {
        std::fprintf(stderr, "usage: %s <ideal|thermal|sonar|authors> <output directory> [frames]\n", argv[0]);
        return 2;
    }
    const std::string mode = argv[1];
    outDir = argv[2];
    const long frames = argc > 3 ? std::stol(argv[3]) : 42;
    poses = std::fopen((outDir + "/poses.csv").c_str(), "w");
    if(poses == nullptr) return 1;
    std::fprintf(poses, "image,body,time,x,y,z,r00,r01,r02,r10,r11,r12,r20,r21,r22,vx,vy,vz,wx,wy,wz\n");
    if(mode == "ideal") return Ideal(frames);
    if(mode == "thermal") return Thermal(frames);
    if(mode == "sonar") return Sonar(frames);
    if(mode == "authors") return Authors(frames);
    return 2;
}
