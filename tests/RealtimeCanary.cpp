#include <spsc/TripleBuffer.h>

#include <string>

int main()
{
    spsc::TripleBuffer<std::string> buffer;
    for (int i{ 0 }; i < 4; ++i)
        buffer.write(std::string(100, 'x'));
}
