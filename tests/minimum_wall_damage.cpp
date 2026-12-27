// Standalone C++17 check. No game, controller or config files.
#include "../include/core/minimum_wall_damage.h"
#include <cassert>
#include <iostream>
#include <random>
#include <string>
#ifdef NDEBUG
#error Enable assertions in this test
#endif
int main() {
    using Wall = MinimumWallDamageSetting;
    Wall a{"initial_wall_damage_p1"}, b{"initial_wall_damage_p2"};
    std::mt19937 rng(35822), reference(35822);
    std::uniform_int_distribution<int> roll(0, 2999);
    a.update(true,rng);
    b.set(1700);
    b.update(true,rng);
    assert(a.floor()==Wall::off && b.floor()==1700 && rng==reference);
    a.select(2);
    a.update(false,rng);
    const int initial=roll(reference);
    assert(a.floor()==initial && b.floor()==1700 && rng==reference);
    a.select(2);
    b.select(2);
    a.update(false,rng);
    b.update(false,rng);
    assert(a.floor()==initial && b.floor()==roll(reference) && rng==reference);
    for(int i=0;i<4096;++i) {
        a.update(true,rng);
        b.update(true,rng);
        int p=roll(reference),q=roll(reference);
        assert(a.floor()==p && b.floor()==q && p<3000 && q<3000);
        for(int tick=0;tick<60;++tick) {
            a.update(false,rng);
            b.update(false,rng);
            assert(a.floor()==p && b.floor()==q);
        }
        assert(rng==reference);
    }
    b.select(0);
    assert(b.floor()==-1);
    b.select(1);
    assert(b.floor()==1700);
    a.reset();
    a.load("-2");
    assert(a.mode()==2 && a.floor()==-1);
    a.update(false,rng);
    assert(a.floor()==roll(reference));
    for(auto s: {"", "-3", "1x", "1.1", "100000000000", "invalid", "-1"}) {
        a.load(s);
        assert(a.mode()==0 && a.floor()==-1);
    }
    for(int i: {0, 1, 100, 2999, 3000, 10000, 10001}) {
        a.load(std::to_string(i));
        assert(a.mode()==1 && a.floor()==std::min(i,10000));
    }
    std::cout<<"PASS  Fixed, Off, malformed and legacy inputs, full range, 4096 deterministic reset pairs and 245760 intervening ticks. No extra draws.\n";
}
