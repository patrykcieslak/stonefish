#include <core/ConsoleSimulationApp.h>
#include <core/SimulationManager.h>
#include <core/ScenarioParser.h>
#include <comms/SimpleUSBL.h>
#include <chrono>
#include <iomanip>
#include <iostream>

class EmptyWorld final : public sf::SimulationManager {
    void BuildScenario() override {}
};
int main(int argc, char** argv) {
    if (argc < 2) return 1;
    const double dt = argc>2 ? std::stod(argv[2]) : 0.001;
    const int repeats = argc>3 ? std::stoi(argv[3]) : 1;
    const double velocity = argc>4 ? std::stod(argv[4]) : 0;
    const double verticalVelocity = argc>5 ? std::stod(argv[5]) : 0;
    if (!(dt>0) || repeats<1) return 1;
    sf::ConsoleSimulationApp app("Acoustic profile", "./", std::make_unique<EmptyWorld>());
    auto* sm = app.GetSimulationManager();
    sm->RestartScenario();
    sf::ScenarioParser parser(sm);
    if (!parser.Parse(argv[1])) {
        for (const auto& message : parser.GetLog())
            if (message.type == sf::MessageType::ERROR) std::cerr << message.text << std::endl;
        return 2;
    }
    auto* rx = dynamic_cast<sf::SimpleUSBL*>(sm->GetComm("receiver"));
    auto* beacon = sm->GetComm("beacon");
    if (!rx || !beacon) return 3;
    const auto initial = beacon->GetDeviceFrame();
    const auto start = std::chrono::steady_clock::now();
    for (int i=0; i<repeats; ++i) {
        rx->GetBeaconInfo().clear();
        const auto sent = sm->GetSimulationTime(true);
        rx->SendMessage(std::vector<uint8_t>{'P','I','N','G'});
        int ticks=0;
        while (rx->GetBeaconInfo().empty() && ticks*dt<10) {
            if (velocity!=0 || verticalVelocity!=0) {
                auto frame = initial;
                frame.setOrigin(initial.getOrigin()+sf::Vector3(velocity*ticks*dt,0,verticalVelocity*ticks*dt));
                beacon->AttachToWorld(frame);
            }
            rx->Update(dt);
            beacon->Update(dt);
            beacon->ProcessMessages();
            rx->ProcessMessages();
            ++ticks;
        }
        if (rx->GetBeaconInfo().empty()) return 4;
        if (i==0) {
            const auto& b=rx->GetBeaconInfo().at(2);
            std::cout << "Columns: range (m), outbound timestamp offset (s), scheduled exchange duration (s)\n";
            std::cout << std::setprecision(16) << "RESULT " << b.range << " " << b.t-sent << " " << ticks*dt << std::endl;
        }
    }
    std::cout << "runtime_s " << std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count() << std::endl;
}
