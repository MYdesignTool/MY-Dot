// Test build only. Observe completed DRAW calls, then exercise the same geometry
// and parameter writer against private copies. No event is sent to the OS or AE.
void probePanel(bool comp, const overlay::View& view, const Effector& e,
                const overlay::Geometry& g, bool drawn) {
    wchar_t path[2048]{};
    size_t size{};
    if (_wgetenv_s(&size,path,2048,L"MYDOT_PANEL_LOG") || size < 2) return;
    FILE* f = nullptr;
    if (_wfopen_s(&f,path,L"a") != 0) return;
    std::fprintf(f,"{\"viewer\":\"%s\",\"drawn\":%d,\"mode\":%d,\"field\":[%f,%f,%f,%f],\"lines\":[",
                 comp ? "comp" : "layer",int(drawn),e.enabled ? int(e.field) : 0,
                 e.x,e.y,e.diameter,e.angle);
    bool first = true;
    for (const auto& line : g.lines) {
        const auto a = line.points.front(), b = line.points[line.points.size()/2];
        std::fprintf(f,"%s[%d,%zu,%f,%f,%f,%f]",first ? "" : ",",int(line.kind),
                     line.points.size(),a.x,a.y,b.x,b.y);
        first = false;
    }
    std::fprintf(f,"],\"grips\":[");
    first = true;
    for (const auto& k : g.knobs) {
        const auto p = k.point;
        const Point click{std::round(p.x),std::round(p.y)};
        const Point end{click.x+12,click.y+16};
        overlay::Drag state{};
        auto test = e;
        PF_ParamDef pos{}, sizeParam{}, angle{};
        sizeParam.u.fs_d.valid_max = 60000;
        fixed(e.x,pos.u.td.x_value);
        fixed(e.y,pos.u.td.y_value);
        sizeParam.u.fs_d.value = e.diameter;
        fixed(e.angle,angle.u.ad.value);
        PF_ParamDef* scratch[]{&pos,&sizeParam,&angle};
        const OverlayIndices indices{0,0,1,2,0,0,0};
        const bool changed = overlay::begin(e,view,g,click,state) && state.handle == k.kind &&
            overlay::drag(state,view,end,test) && writeValue(scratch,indices,k.kind,test);
        int flags = 0;
        for (int i=0;i<3;++i)
            if (scratch[i]->uu.change_flags & PF_ChangeFlag_CHANGED_VALUE) flags |= 1<<i;
        std::fprintf(f,"%s[%d,%f,%f,%d,%f,%f,%f,%f]",first ? "" : ",",int(k.kind),p.x,p.y,
            changed ? flags : 0,pos.u.td.x_value/one,pos.u.td.y_value/one,
            sizeParam.u.fs_d.value,angle.u.ad.value/one);
        first = false;
    }
    std::fprintf(f,"]}\n");
    std::fclose(f);
}
