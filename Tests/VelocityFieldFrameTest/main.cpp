#include <entities/forcefields/Jet.h>
#include <entities/forcefields/Pipe.h>
#include <cmath>

static bool checkRing(const sf::Renderable& ring, const sf::Vector3& center,
                      const sf::Vector3& axis, float radius)
{
    const auto points = ring.GetDataAsPoints();
    if(!points || points->empty())
        return false;
    for(const auto& point : *points)
    {
        const auto world = glm::vec3(ring.model * glm::vec4(point, 1.f));
        const auto offset = world - sf::glVectorFromVector(center);
        if(!(std::abs(glm::dot(offset, sf::glVectorFromVector(axis))) < 1e-5f &&
             std::abs(glm::length(offset) - radius) < 1e-5f))
            return false;
    }
    return true;
}

int main()
{
    const sf::Vector3 origin(1, -2, 3);
    sf::VelocityFieldUBO ubo{};
    for(const auto& direction : {sf::Vector3(0, 0, 1), sf::Vector3(1, 1, 0),
                                 sf::Vector3(2, -3, 4), sf::Vector3(0, -1, 0)})
    {
        const auto axis = direction.normalized();
        sf::Jet jet(origin, direction, 0.5, 2);
        auto jetItems = jet.Render(ubo);
        if(jetItems.empty() || !checkRing(jetItems[0], origin, axis, 0.5f))
            return 1;

        const auto end = origin + direction;
        sf::Pipe pipe(origin, end, 0.5, 0.25, 2, 1);
        auto pipeItems = pipe.Render(ubo);
        if(pipeItems.size() < 2 || !checkRing(pipeItems[0], origin, axis, 0.5f)
           || !checkRing(pipeItems[1], end, axis, 0.25f))
            return 2;
    }
    return 0;
}
