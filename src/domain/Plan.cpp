#include "domain/Plan.h"

#include <algorithm>
#include <unordered_set>

#include "domain/Names.h"

namespace SW::Domain
{
    namespace
    {
        template <class T>
        T* FindById(std::vector<T>& a_items, const std::string& a_id)
        {
            const auto it = std::ranges::find(a_items, a_id, &T::id);
            return it == a_items.end() ? nullptr : &*it;
        }

        template <class T>
        const T* FindById(const std::vector<T>& a_items, const std::string& a_id)
        {
            const auto it = std::ranges::find(a_items, a_id, &T::id);
            return it == a_items.end() ? nullptr : &*it;
        }
    }

    Structure BuildStructure(const Plan& a_plan, const std::vector<Unit>& a_genericUnits, const std::vector<Post>& a_genericPosts)
    {
        Structure out;
        if (a_plan.baseGeneric) {
            out.units = a_genericUnits;
            out.posts = a_genericPosts;
        }

        // ---------------------------------------------------------------- removals (units with sub-units and posts)
        for (const auto& id : a_plan.removeUnits) {
            if (!FindById(out.units, id)) {
                out.issues.push_back({ "cmd.warn.planUnknownUnit", id });
                continue;
            }
            std::unordered_set<std::string> doomed{ id };
            for (bool grew = true; grew;) {
                grew = false;
                for (const auto& u : out.units) {
                    if (!doomed.contains(u.id) && doomed.contains(u.parent)) {
                        doomed.insert(u.id);
                        grew = true;
                    }
                }
            }
            std::erase_if(out.units, [&](const Unit& u) { return doomed.contains(u.id); });
            std::erase_if(out.posts, [&](const Post& p) { return doomed.contains(p.unit); });
            ++out.changes;
        }
        for (const auto& id : a_plan.removePosts) {
            if (std::erase_if(out.posts, [&](const Post& p) { return p.id == id; }) == 0) {
                out.issues.push_back({ "cmd.warn.planUnknownPost", id });
                continue;
            }
            ++out.changes;
        }

        // ---------------------------------------------------------------- units: override or add
        std::unordered_set<std::string> renamedUnits;
        for (const auto& pu : a_plan.units) {
            if (pu.id.empty()) {
                continue;
            }
            auto* unit = FindById(out.units, pu.id);
            if (!unit) {
                // a full custom structure may reuse a generic unit as its starting point
                Unit fresh;
                if (const auto* generic = FindById(a_genericUnits, pu.id)) {
                    fresh = *generic;
                } else {
                    fresh.id = pu.id;
                    fresh.name = pu.id;
                    fresh.parent = out.units.empty() ? std::string{} : out.units.front().id;
                }
                out.units.push_back(std::move(fresh));
                unit = &out.units.back();
            }
            if (pu.name && *pu.name != unit->name) {
                unit->name = *pu.name;
                unit->nameZh = pu.nameZh.value_or(*pu.name);
                renamedUnits.insert(unit->id);
            } else if (pu.nameZh && *pu.nameZh != unit->nameZh) {
                unit->nameZh = *pu.nameZh;
                renamedUnits.insert(unit->id);
            }
            if (pu.parent) unit->parent = *pu.parent;
            if (pu.location) unit->location = *pu.location;
            if (pu.kind) unit->kind = *pu.kind;
            if (pu.order) unit->order = *pu.order;
            ++out.changes;
        }
        // the generic report line of a post names its unit
        for (auto& post : out.posts) {
            if (renamedUnits.contains(post.unit)) {
                post.num = 0;
            }
        }

        // ---------------------------------------------------------------- posts: override or add
        for (const auto& pp : a_plan.posts) {
            if (pp.id.empty()) {
                continue;
            }
            auto* post = FindById(out.posts, pp.id);
            if (!post) {
                Post fresh;
                if (const auto* generic = FindById(a_genericPosts, pp.id)) {
                    fresh = *generic;
                } else {
                    fresh.id = pp.id;
                    fresh.name = pp.id;
                    fresh.num = 0;
                    fresh.type = "other";
                    if (!pp.unit) {
                        out.issues.push_back({ "cmd.warn.planPostWithoutUnit", pp.id });
                        continue;
                    }
                }
                out.posts.push_back(std::move(fresh));
                post = &out.posts.back();
            }
            bool renamed = false;
            if (pp.name && *pp.name != post->name) {
                post->name = *pp.name;
                post->nameZh = pp.nameZh.value_or(*pp.name);
                renamed = true;
            } else if (pp.nameZh && *pp.nameZh != post->nameZh) {
                post->nameZh = *pp.nameZh;
                renamed = true;
            }
            if (pp.unit && *pp.unit != post->unit) {
                post->unit = *pp.unit;
                renamed = true;
            }
            if (renamed) {
                post->num = 0;
            }
            if (pp.type) {
                if (Names::IsPostType(*pp.type)) {
                    post->type = *pp.type;
                } else {
                    out.issues.push_back({ "cmd.warn.planUnknownType", pp.id });
                    post->type = "other";
                }
            }
            if (pp.grade) post->grade = *pp.grade;
            if (pp.role) post->role = *pp.role;
            if (pp.slots) post->slots = std::max(1, *pp.slots);
            if (pp.order) post->order = *pp.order;
            if (pp.chief) post->chief = *pp.chief;
            if (pp.auxiliary) post->auxiliary = *pp.auxiliary;
            ++out.changes;
        }

        // posts of units that no longer exist
        std::erase_if(out.posts, [&](const Post& p) {
            if (FindById(out.units, p.unit)) {
                return false;
            }
            out.issues.push_back({ "cmd.warn.planPostWithoutUnit", p.id });
            return true;
        });
        return out;
    }
}
