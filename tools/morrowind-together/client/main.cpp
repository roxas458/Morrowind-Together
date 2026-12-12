#include "container_probe.hpp"

int main(int argc, char** argv)
{
    if (argc == 2 && std::string_view(argv[1]) == "--mt-container-probe")
        return mwmp::runContainerProbe();
    if (argc == 2 && std::string_view(argv[1]) == "--mt-container-restart-probe")
        return mwmp::runContainerProbe(true);
    return mwmp::runClientConnectionCheck(argc, argv);
}
