#include "domain/Types.h"

namespace SW::Domain
{
    namespace
    {
        template <class T, class Key>
        void Index(const std::vector<T>& a_items, std::unordered_map<std::string, std::size_t>& a_index, Key a_key)
        {
            a_index.clear();
            for (std::size_t i = 0; i < a_items.size(); ++i) {
                a_index.try_emplace(a_key(a_items[i]), i);
            }
        }

        template <class T>
        const T* Find(const std::vector<T>& a_items, const std::unordered_map<std::string, std::size_t>& a_index, const std::string& a_key)
        {
            const auto it = a_index.find(a_key);
            return it == a_index.end() ? nullptr : &a_items[it->second];
        }
    }

    void Roster::RebuildIndexes()
    {
        Index(members, memberIndex, [](const Member& a) { return a.id; });
        Index(units, unitIndex, [](const Unit& a) { return a.id; });
        Index(posts, postIndex, [](const Post& a) { return a.id; });
        Index(ladder, rankIndex, [](const RankDef& a) { return a.code; });
    }

    const Member* Roster::FindMember(const std::string& a_id) const { return Find(members, memberIndex, a_id); }
    const Unit*   Roster::FindUnit(const std::string& a_id) const { return Find(units, unitIndex, a_id); }
    const Post*   Roster::FindPost(const std::string& a_id) const { return Find(posts, postIndex, a_id); }
    const RankDef* Roster::FindRank(const std::string& a_code) const { return Find(ladder, rankIndex, a_code); }
}
