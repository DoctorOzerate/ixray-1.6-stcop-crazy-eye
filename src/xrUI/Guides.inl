struct GuideLine
{
    int axis;
    float px;
};
struct GuideTools
{
    xr_vector<GuideLine> lines;
    bool snap = true, locked = false;
    float radius = 6, position = 100;
    int drag = -1, hover = -1, hit[2]{-1, -1};
    float original = 0;
    bool fresh = false;
    void cancel()
    {
        if (drag >= 0 && drag < int(lines.size()))
        {
            if (fresh)
                lines.erase(lines.begin() + drag);
            else
                lines[drag].px = original;
        }
        drag = hover = -1;
    }
    void save(std::ostream &out)
    {
        out << " G2 " << snap << ' ' << locked << ' ' << radius << ' ' << lines.size();
        for (auto g : lines)
            out << ' ' << g.axis << ' ' << g.px;
    }
    bool load(std::istream &in, bool visible, ImVec2 xy)
    {
        GuideTools temp;
        in >> std::ws;
        if (in.eof())
        {
            if (visible)
                temp.lines = {{0, xy.x}, {1, xy.y}};
        }
        else
        {
            std::string version;
            int count;
            if (!(in >> version >> temp.snap >> temp.locked >> temp.radius >> count) || version != "G2" || count < 0 ||
                count > 1024 || !(temp.radius >= 1 && temp.radius <= 32))
                return false;
            for (int i = 0; i < count; ++i)
            {
                GuideLine g{};
                if (!(in >> g.axis >> g.px) || (g.axis != 0 && g.axis != 1) || !std::isfinite(g.px))
                    return false;
                temp.lines.push_back(g);
            }
        }
        *this = std::move(temp);
        return true;
    }
};
GuideTools &Guides()
{
    static GuideTools g;
    return g;
}
float GuideDelta(int axis, float start, float width, int side, float scale)
{
    auto &g = Guides();
    float best = g.radius + 1;
    g.hit[axis] = -1;
    for (int i = 0; i < int(g.lines.size()); ++i)
    {
        auto line = g.lines[i];
        if (line.axis != axis)
            continue;
        for (int j = 0; j < 3; ++j)
        {
            if (side && j != (side < 0 ? 0 : 2))
                continue;
            float delta = line.px - (start + width * j * .5f);
            if (side && width + side * delta < scale)
                continue;
            if (fabsf(delta) <= g.radius && fabsf(delta) < fabsf(best))
            {
                best = delta;
                g.hit[axis] = i;
            }
        }
    }
    return g.hit[axis] < 0 ? 0 : best / scale;
}
void SnapGuides(Fvector2 &pos, Fvector2 &size, const Fvector2 &rawPos, const Fvector2 &rawSize);
