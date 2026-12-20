#include "graph/GraphCompiler.h"
#include "graph/GraphSerializer.h"
#include "../common/ToolArgs.h"

#include <iostream>
#include <string>

int main(int argc, char** argv) {
    irrcry::tools::Utf8Arguments utf8Args(argc, argv); argc=utf8Args.argc(); argv=utf8Args.argv();
    if (argc != 3) {
        std::cerr << "Usage: irrcry-graph-compiler <input.graph.xml> <output.icgr>\n";
        return 2;
    }

    const auto outputPath = irrcry::tools::pathFromUtf8(argv[2]);
    irrcry::tools::createParentDirectories(outputPath);
    irrcry::graph::Graph graph;
    std::string error;
    if (!irrcry::graph::GraphSerializer::loadFromFile(argv[1], graph, &error)) {
        std::cerr << "Graph XML load failed: " << error << '\n';
        return 1;
    }

    if (!irrcry::graph::GraphCompiler::compileToFile(graph, argv[2], &error)) {
        std::cerr << "Graph compile failed: " << error << '\n';
        return 1;
    }

    std::cout << "Compiled " << graph.nodes().size() << " nodes and "
              << graph.links().size() << " links to " << irrcry::tools::pathToUtf8(outputPath) << '\n';
    return 0;
}
