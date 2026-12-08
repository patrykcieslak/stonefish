#include <core/ConsoleSimulationApp.h>
#include <core/SimulationManager.h>
#include <core/ScenarioParser.h>
#include <comms/SimpleUSBL.h>
#include <cmath>
#include <iostream>
#include <iomanip>

class EmptyWorld final : public sf::SimulationManager {
    void BuildScenario() override {}
};
class Parser : public sf::ScenarioParser {
public:
    using ScenarioParser::ScenarioParser;
    using ScenarioParser::ParseComm;
};

int main() {
    sf::ConsoleSimulationApp app("USBL calibration", "./", std::make_unique<EmptyWorld>());
    Parser parser(app.GetSimulationManager());
    std::cout << std::setprecision(14);
    for (double dt : {0.01, 0.001}) {
        for (const std::string speed : {"", "1531", "1561.62", "1500.38", "0", "-1", "nan", "inf"}) {
            const auto option = speed.empty() ? "" : " receiver_sound_speed='" + speed + "'";
            const auto xml = "<comm name='receiver' type='simple_usbl' device_id='1'>"
                "<specs min_vertical_fov='0' max_vertical_fov='360' range='2000'" + option +
                "/><connect device_id='2' occlusion_test='false'/></comm>";
            tinyxml2::XMLDocument doc;
            if (doc.Parse(xml.c_str()) != tinyxml2::XML_SUCCESS) return 1;
            auto device = parser.ParseComm(doc.RootElement(), "");
            const double assumed = speed.empty() ? 1531 : std::stod(speed);
            if (!std::isfinite(assumed) || assumed <= 0) {
                if (device) return 2;
                continue;
            }
            auto* rx = dynamic_cast<sf::SimpleUSBL*>(device.get());
            if (!rx) return 3;
            sf::AcousticModem beacon("beacon", 2, 0, 360, 2000);
            auto frame = sf::Transform::getIdentity();
            rx->AttachToWorld(frame);
            frame.setOrigin(sf::Vector3(300,0,400));
            beacon.AttachToWorld(frame);
            beacon.SetOcclusionTest(false);
            const auto sent = app.GetSimulationManager()->GetSimulationTime(true);
            rx->SendMessage(std::vector<uint8_t>{'P','I','N','G'});
            int ticks = 0;
            while (rx->GetBeaconInfo().empty() && ticks*dt < 2) {
                rx->Update(dt);
                beacon.Update(dt);
                beacon.ProcessMessages();
                rx->ProcessMessages();
                ++ticks;
            }
            if (rx->GetBeaconInfo().empty()) return 4;
            const auto& b = rx->GetBeaconInfo().at(2);
            const double expected = speed=="1561.62" ? 510 : speed=="1500.38" ? 490 : 500;
            const double derivedRTT = 2*(b.t-sent);
            std::cout << dt << " " << (speed.empty()?"legacy":speed) << " " << b.range << " "
                      << expected << " " << b.range-expected << " " << derivedRTT << " " << ticks*dt << std::endl;
            if (!(std::abs(b.range-expected)<1e-7 && std::abs(derivedRTT-1000./1531)<1e-9
                  && (b.relPos-frame.getOrigin()*(expected/500)).length()<1e-7)) return 5;
        }
    }
}
