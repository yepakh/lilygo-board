#pragma once
#include <algorithm>
#include <string>
#include <cstring>
#include <cmath>
#include <cstdint>
using std::min; using std::max;
constexpr double PI = 3.141592653589793;
class String : public std::string {
public:
 using std::string::string;
 String(const std::string &v):std::string(v){}
 String(int v):std::string(std::to_string(v)){}
 void remove(size_t pos) { erase(pos); }
};
