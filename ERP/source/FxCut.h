#pragma once
#include "FxMath.h"
#include <map>
#include <set>
#include <vector>

namespace ak {
struct CutEdge {Vec3 a,b;};
// Stitch actual boundary loops. Separate limbs get separate caps; concave
// outlines are triangulated rather than joined to one global fan center.
inline std::vector<std::array<Vec3,3>> CapCut(const std::vector<CutEdge>& edges) {
    std::map<std::array<int,3>,size_t> ids;
    std::vector<Vec3> points;
    std::vector<std::vector<size_t>> neighbors;
    const auto node=[&](Vec3 p) {
        const std::array<int,3> key={int(std::round(p.x*1000)),int(std::round(p.y*1000)),int(std::round(p.z*1000))};
        const auto found=ids.find(key);if(found!=ids.end())return found->second;
        const size_t index=points.size();ids[key]=index;points.push_back(p);neighbors.emplace_back();return index;
    };
    std::set<std::array<size_t,2>> unique;
    for(const auto& edge:edges) {
        const size_t a=node(edge.a),b=node(edge.b);if(a==b||!unique.insert({std::min(a,b),std::max(a,b)}).second)continue;
        neighbors[a].push_back(b);neighbors[b].push_back(a);
    }
    std::vector<bool> visited(points.size());std::vector<std::array<Vec3,3>> result;
    const auto tangent=Normalize({1,0,-.35f});
    for(size_t first=0;first<points.size();++first) {
        if(visited[first]||neighbors[first].size()!=2)continue;
        std::vector<size_t> loop;size_t current=first,previous=SIZE_MAX;
        while(!visited[current]&&neighbors[current].size()==2) {
            visited[current]=true;loop.push_back(current);
            const auto& next=neighbors[current];const size_t following=next[0]==previous?next[1]:next[0];
            previous=current;current=following;
        }
        if(current!=first||loop.size()<3)continue;
        const auto origin=points[first];
        const auto cross=[&](size_t a,size_t b,size_t c) {
            const auto u=points[b]-points[a],v=points[c]-points[a];return Dot(u,tangent)*v.y-u.y*Dot(v,tangent);
        };
        float area=0;
        for(size_t i=0;i<loop.size();++i) {
            const auto a=points[loop[i]]-origin,b=points[loop[(i+1)%loop.size()]]-origin;
            area+=Dot(a,tangent)*b.y-a.y*Dot(b,tangent);
        }
        if(std::abs(area)<1.e-7f)continue;const float winding=area>0?1.f:-1.f;
        std::vector<std::array<Vec3,3>> cap;
        while(loop.size()>3) {
            bool removed=false;
            for(size_t i=0;i<loop.size();++i) {
                const size_t a=loop[(i+loop.size()-1)%loop.size()],b=loop[i],c=loop[(i+1)%loop.size()];
                const float turn=cross(a,b,c)*winding;
                if(std::abs(turn)<1.e-7f){loop.erase(loop.begin()+i);removed=true;break;}
                if(turn<0)continue;
                bool inside=false;
                for(auto p:loop)if(p!=a&&p!=b&&p!=c&&cross(a,b,p)*winding>=-1.e-7f&&cross(b,c,p)*winding>=-1.e-7f&&cross(c,a,p)*winding>=-1.e-7f){inside=true;break;}
                if(inside)continue;
                cap.push_back({points[a],points[b],points[c]});loop.erase(loop.begin()+i);removed=true;break;
            }
            if(!removed)break;
        }
        if(loop.size()==3){cap.push_back({points[loop[0]],points[loop[1]],points[loop[2]]});result.insert(result.end(),cap.begin(),cap.end());}
    }
    return result;
}
}
