#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

struct ClutterVertex
{
    float position[3];
    float texcoord[2];
};

bool NamesStillClutter(const char* modelName);

class StillClutterCatalog
{
public:
    void Add(const std::vector<ClutterVertex>& model);
    void NoteReadable() { m_readable = true; }
    bool Readable() const { return m_readable; }
    size_t Models() const { return m_models.size(); }
    bool Holds(const std::vector<ClutterVertex>& part) const;

private:
    struct Place
    {
        uint32_t model;
        uint32_t vertex;
    };

    bool PartOf(const std::vector<ClutterVertex>& model, uint32_t anchor,
                const std::vector<ClutterVertex>& part) const;

    std::vector<std::vector<ClutterVertex>> m_models;
    std::unordered_map<uint64_t, std::vector<Place>> m_places;
    bool m_readable = false;
};

const StillClutterCatalog& ClientStillClutter();
