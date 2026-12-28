#include "hypr3d/math.hpp"

namespace hypr3d {

namespace {
Mat4 rotationAxisX(double degrees) {
    const double radians = degrees * PI / 180.0;
    const double c = std::cos(radians);
    const double s = std::sin(radians);
    Mat4 result = Mat4::identity();
    result.m[5] = c;
    result.m[6] = s;
    result.m[9] = -s;
    result.m[10] = c;
    return result;
}

Mat4 rotationAxisY(double degrees) {
    const double radians = degrees * PI / 180.0;
    const double c = std::cos(radians);
    const double s = std::sin(radians);
    Mat4 result = Mat4::identity();
    result.m[0] = c;
    result.m[2] = -s;
    result.m[8] = s;
    result.m[10] = c;
    return result;
}

Mat4 rotationAxisZ(double degrees) {
    const double radians = degrees * PI / 180.0;
    const double c = std::cos(radians);
    const double s = std::sin(radians);
    Mat4 result = Mat4::identity();
    result.m[0] = c;
    result.m[1] = s;
    result.m[4] = -s;
    result.m[5] = c;
    return result;
}
}  // namespace

Mat4 Mat4::rotationX(double degrees) { return rotationAxisX(degrees); }
Mat4 Mat4::rotationY(double degrees) { return rotationAxisY(degrees); }
Mat4 Mat4::rotationZ(double degrees) { return rotationAxisZ(degrees); }

}  // namespace hypr3d
