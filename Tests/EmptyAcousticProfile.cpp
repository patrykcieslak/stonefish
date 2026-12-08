#include <core/ConsoleSimulationApp.h>
#include <core/SimulationManager.h>
#include <entities/forcefields/Ocean.h>
#include <comms/SimpleUSBL.h>
#include <cmath>
#include <iostream>

class EmptyWorld final : public sf::SimulationManager {
    void BuildScenario() override {}
};

int main() {
    sf::ConsoleSimulationApp app("Empty acoustic profile", "./", std::make_unique<EmptyWorld>());
    auto* sm = app.GetSimulationManager();
    sm->RestartScenario();
    sm->EnableOcean();
    auto* ocean = sm->GetOcean();
    if (ocean->HasSoundSpeedProfile()) return 1;
    const sf::Vector3 origin(0,0,20);
    for (double length : {0., 10., 100.}) {
        const auto step = ocean->AdvanceSound(origin, origin+sf::Vector3(length,0,0), .01);
        const double expectedDistance = length == 100 ? 15.31 : length;
        if (!(std::abs(step.first-expectedDistance)<1e-10 &&
              std::abs(step.second-expectedDistance/1531)<1e-12)) return 2;
    }

    // Activate the profile after the outbound arrival, before the ACK propagates.
    sf::SimpleUSBL rx("rx",1,0,360,1000);
    sf::AcousticModem beacon("beacon",2,0,360,1000);
    auto frame = sf::Transform::getIdentity();
    rx.AttachToWorld(frame);
    frame.setOrigin(sf::Vector3(100,0,0));
    beacon.AttachToWorld(frame);
    rx.SetOcclusionTest(false);
    beacon.SetOcclusionTest(false);
    rx.Connect(2);
    const double sent=sm->GetSimulationTime(true);
    rx.SendMessage(std::vector<uint8_t>{'P','I','N','G'});
    for (int i=0;i<100 && rx.GetBeaconInfo().empty();++i) {
        rx.Update(.01);
        beacon.Update(.01);
        if (beacon.GetRxBufferCount() && !ocean->HasSoundSpeedProfile())
            if (!ocean->SetSoundSpeedProfile({{0,1500}}).empty()) return 3;
        beacon.ProcessMessages();
        rx.ProcessMessages();
    }
    if (rx.GetBeaconInfo().empty()) return 4;
    const auto& b=rx.GetBeaconInfo().at(2);
    if (!(std::abs(b.t-sent-100./1531)<1e-10 &&
          std::abs(b.range-1531*(100./1531+100./1500)/2)<1e-8)) return 5;
    std::cout << "Empty profile partial, arrival, zero-length and mixed-leg checks passed.\n";
}
