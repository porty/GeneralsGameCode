#include "Common/DiscreteCircle.h"
#include <set>
#include <utility>
#include <cstdlib>
using Points = std::set<std::pair<int, int> >;
static void collect(Int left, Int right, Int y, void *context)
{
    Points &points = *static_cast<Points *>(context);
    for (Int x = left; x <= right; ++x) points.insert(std::make_pair(x, y));
}
int main()
{
    for (int radius = 0; radius <= 32; ++radius) {
        DiscreteCircle circle(40, 40, radius);
        Points points;
        circle.drawCircle(collect, &points);
        if (!points.count(std::make_pair(40,40))) return EXIT_FAILURE;
        for (const auto &point : points) {
            if (!points.count(std::make_pair(80-point.first,point.second)) ||
                !points.count(std::make_pair(point.first,80-point.second))) return EXIT_FAILURE;
        }
        if (radius == 0 && points.size() != 1) return EXIT_FAILURE;
    }
}
