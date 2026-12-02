#include "InhibitBackend.h"
#include "LinuxBackend.h"

std::unique_ptr<InhibitBackend> InhibitBackend::create()
{
    return std::make_unique<LinuxBackend>();
}
