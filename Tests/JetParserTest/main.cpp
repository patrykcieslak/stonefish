#include <core/ConsoleSimulationApp.h>
#include <core/ScenarioParser.h>
#include <core/SimulationManager.h>
#include <entities/forcefields/VelocityField.h>

struct Manager : sf::SimulationManager
{
    void BuildScenario() override {}
};

struct Parser : sf::ScenarioParser
{
    using ScenarioParser::ScenarioParser;
    using ScenarioParser::ParseVelocityField;
};

int main()
{
    sf::ConsoleSimulationApp app("JetParserTest", "./", std::make_unique<Manager>());
    Parser parser(app.GetSimulationManager());
    tinyxml2::XMLDocument doc;
    if(doc.Parse(R"(<current type="jet"><center xyz="0 0 3"/><outlet radius="0.2"/>
                        <velocity xyz="0 2 0"/></current>)") != tinyxml2::XML_SUCCESS)
        return 1;

    auto* node = doc.RootElement();
    auto jet = parser.ParseVelocityField(node);
    if(!jet || !(jet->GetVelocityAtPoint(sf::Vector3(0, 1, 3)).distance(sf::Vector3(0, 2, 0)) < 1e-6))
        return 2;

    for(auto* velocity : {"0 0 0", "0 1e-25 0", "nan 0 0", "0 inf 0", "1e300 0 0"})
    {
        node->FirstChildElement("velocity")->SetAttribute("xyz", velocity);
        if(parser.ParseVelocityField(node))
            return 3;
    }
    node->FirstChildElement("velocity")->SetAttribute("xyz", "0 2 0");
    for(auto* radius : {"0", "-1", "inf", "nan"})
    {
        node->FirstChildElement("outlet")->SetAttribute("radius", radius);
        if(parser.ParseVelocityField(node))
            return 4;
    }
    node->FirstChildElement("outlet")->SetAttribute("radius", "0.2");
    node->SetName("wind");
    node->FirstChildElement("center")->SetAttribute("xyz", "0 nan 0");
    if(parser.ParseVelocityField(node))
        return 5;

    node->SetAttribute("type", "uniform");
    node->FirstChildElement("velocity")->SetAttribute("xyz", "0 0 0");
    return parser.ParseVelocityField(node) ? 0 : 6;
}
