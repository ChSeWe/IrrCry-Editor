#include "material/MaterialGraph.h"

#include <cassert>
#include <iostream>

using namespace irrcry;

int main() {
    material::Graph graph;
    material::Node value; value.id = 1; value.kind = material::NodeKind::Scalar; value.name = "Input"; value.value = {0.5f};
    material::Node inverseSine; inverseSine.id = 2; inverseSine.kind = material::NodeKind::ArcSine; inverseSine.name = "Arc Sine";
    material::Node output; output.id = 3; output.kind = material::NodeKind::Output; output.name = "Material Output";
    assert(graph.addNode(value));
    assert(graph.addNode(inverseSine));
    assert(graph.addNode(output));
    graph.outputNode = 3;
    std::string error;
    assert(graph.connect({1, 2, "value"}, &error));
    assert(graph.connect({2, 3, "Roughness"}, &error));

    const auto json = material::serializeGraphJson(graph);
    material::Graph decoded;
    assert(material::parseGraphJson(json, decoded, &error));
    assert(decoded.nodes.size() == 3);

    material::Compiler compiler;
    const auto compiled = compiler.compile(decoded, shader::Target::KeplerGL33);
    if (!compiled.shader.success) {
        std::cerr << (compiled.diagnostics.empty() ? "material compile failed" : compiled.diagnostics.front()) << '\n';
        return 2;
    }
    assert(compiled.shader.fragmentSource.find("asin(") != std::string::npos);

    material::Graph procedural;
    material::Node checker; checker.id = 10; checker.kind = material::NodeKind::TextureChecker; checker.name = "Checker";
    material::Node proceduralOutput; proceduralOutput.id = 11; proceduralOutput.kind = material::NodeKind::Output; proceduralOutput.name = "Output";
    assert(procedural.addNode(checker)); assert(procedural.addNode(proceduralOutput));
    procedural.outputNode = 11;
    assert(procedural.connect({10, 11, "BaseColor"}, &error));
    const auto proceduralJson = material::serializeGraphJson(procedural);
    material::Graph proceduralRoundTrip;
    assert(material::parseGraphJson(proceduralJson, proceduralRoundTrip, &error));
    const auto proceduralCompiled = compiler.compile(proceduralRoundTrip, shader::Target::KeplerGL33);
    if (!proceduralCompiled.shader.success) {
        std::cerr << (proceduralCompiled.diagnostics.empty() ? "procedural material compile failed" : proceduralCompiled.diagnostics.front()) << '\n';
        return 3;
    }
    assert(proceduralCompiled.shader.fragmentSource.find("floor(") != std::string::npos);
    assert(proceduralCompiled.shader.fragmentSource.find("mod(") != std::string::npos);
    std::cout << "Material graph math and procedural-texture lowering passed\n";
    return 0;
}
