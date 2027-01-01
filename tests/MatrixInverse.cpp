// Standalone C++17 driver. See validate.py for the independent oracle.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <string>
#include <jibbs/matrix/Matrix3x3.h>

template<class T> using M = Matrix3x3<T>;
template<class T> void check(const M<T>& a)
{
    static_assert(sizeof(M<T>) == 9*sizeof(T) && alignof(M<T>) == alignof(T));
    const auto x = a.Inverse();
#ifndef SDK_M1_BASELINE
    auto copy = a;
    M<T> zero;
    M<T> sentinel(9,8,7,6,5,4,3,2,1), out = sentinel;
    const bool ok = a.TryInverse(out);
    if (copy.TryInverse(copy) != ok ||
        std::memcmp(&copy, ok ? &x : &a, sizeof(a)) ||
        std::memcmp(&out, ok ? &x : &sentinel, sizeof(a)) ||
        (!ok && std::memcmp(&x, &zero, sizeof(a)))) std::exit(2);
    std::cout << ok;
#else
    std::cout << -1;
#endif
    for (auto v : {x.e11,x.e12,x.e13,x.e21,x.e22,x.e23,x.e31,x.e32,x.e33})
        std::cout << ' ' << v;
    std::cout << '\n';
}

template<class T> void benchmark(const char* kind, M<T> a)
{
    using Clock = std::chrono::steady_clock;
    volatile T seed = a.e11;
    volatile T sink = 0;
    for (int trial=0; trial<9; ++trial) {
        auto start = Clock::now();
        for (int i=0; i<100000; ++i) {
            a.e11 = seed + T(i%13)*T(1e-6);
            auto v = a.Inverse();
            sink = sink + v.e11+v.e12+v.e13+v.e21+v.e22+v.e23+v.e31+v.e32+v.e33;
        }
        auto ns = std::chrono::duration<double,std::nano>(Clock::now()-start).count();
        std::cout << sizeof(T) << ',' << kind << ',' << trial << ',' << ns/100000 << ',' << sink << '\n';
    }
}
template<class T> void bench()
{
    benchmark<T>("identity",{1,0,0,0,1,0,0,0,1});
    benchmark<T>("rotation",{1,0,0,0,T(.8),T(-.6),0,T(.6),T(.8)});
    benchmark<T>("general",{2,-3,1,0,4,2,7,2,-1});
    benchmark<T>("inertia",{3400,-10,9,-10,4300,12,9,12,2500});
}
int main(int argc, char**)
{
    std::cout << std::setprecision(17);
    if (argc>1) { bench<float>(); bench<double>(); return 0; }
    std::string type, value;
    while (std::cin >> type) {
        double v[9];
        for (auto& n:v) {
            if (!(std::cin >> value)) return 1;
            n=std::strtod(value.c_str(),nullptr);
        }
        M<double> a(v[0],v[1],v[2],v[3],v[4],v[5],v[6],v[7],v[8]);
        if (type=="float") check(a.toFloat());
        else check(a);
    }
}
