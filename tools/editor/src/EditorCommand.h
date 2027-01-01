// SPDX-License-Identifier: MIT
#pragma once

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

#include "kay/core/Types.h"
#include "kay/scene/Level.h"

namespace kay::editor
{

// What makes a list out of another one: the elements that are others, when there are as many, or the part of
// the list that changes, when some come, go or move.
template <typename T>
class ListChange
{
public:
    ListChange(const std::vector<T>& before, const std::vector<T>& after)
    {
        if (before.size() == after.size())
        {
            for (usize i = 0; i < before.size(); ++i)
            {
                if (!(before[i] == after[i]))
                {
                    m_replaced.push_back({i, before[i], after[i]});
                }
            }
            return;
        }
        // The same at the beginning and at the end; what is left in between.
        const usize shorter = std::min(before.size(), after.size());
        while (m_first < shorter && before[m_first] == after[m_first])
        {
            ++m_first;
        }
        usize last = 0;
        while (last < shorter - m_first && before[before.size() - 1 - last] == after[after.size() - 1 - last])
        {
            ++last;
        }
        m_before.assign(at(before, m_first), at(before, before.size() - last));
        m_after.assign(at(after, m_first), at(after, after.size() - last));
    }

    void apply(std::vector<T>& list) const
    {
        for (const Replaced& element : m_replaced)
        {
            list[element.index] = element.after;
        }
        exchange(list, m_before.size(), m_after);
    }
    void revert(std::vector<T>& list) const
    {
        for (const Replaced& element : m_replaced)
        {
            list[element.index] = element.before;
        }
        exchange(list, m_after.size(), m_before);
    }

    [[nodiscard]] bool isEmpty() const { return m_replaced.empty() && m_before.empty() && m_after.empty(); }
    // Whether the list has as many elements before and after.
    [[nodiscard]] bool keepsSize() const { return m_before.empty() && m_after.empty(); }

    // Takes in the change that comes after this one. Both keep the size (assert, in EditorCommand::merge).
    void merge(const ListChange& next)
    {
        for (const Replaced& element : next.m_replaced)
        {
            const auto found = std::ranges::find(m_replaced, element.index, &Replaced::index);
            if (found == m_replaced.end())
            {
                m_replaced.push_back(element);
            }
            else
            {
                found->after = element.after;
            }
        }
        std::erase_if(m_replaced, [](const Replaced& element) { return element.before == element.after; });
    }

    // What `bytesOf` says of each element that is kept here, added up.
    template <typename BytesOf>
    [[nodiscard]] usize systemMemoryBytes(const BytesOf& bytesOf) const
    {
        usize bytes = 0;
        for (const Replaced& element : m_replaced)
        {
            bytes += sizeof(Replaced) - 2 * sizeof(T) + bytesOf(element.before) + bytesOf(element.after);
        }
        for (const std::vector<T>* const list : {&m_before, &m_after})
        {
            for (const T& element : *list)
            {
                bytes += bytesOf(element);
            }
        }
        return bytes;
    }

private:
    struct Replaced
    {
        usize index = 0;
        T before;
        T after;
    };

    [[nodiscard]] static auto at(const std::vector<T>& list, usize index)
    {
        return list.begin() + static_cast<std::ptrdiff_t>(index);
    }
    // Puts `now` in the place of the `count` elements from m_first on.
    void exchange(std::vector<T>& list, usize count, const std::vector<T>& now) const
    {
        const auto first = list.erase(at(list, m_first), at(list, m_first + count));
        list.insert(first, now.begin(), now.end());
    }

    std::vector<Replaced> m_replaced;
    usize m_first = 0;
    std::vector<T> m_before;
    std::vector<T> m_after;
};

// A step of the work on a level, which can be taken back: what it has changed, before and after. Moving a
// node, giving a light another color, making and deleting nodes are all this.
class EditorCommand
{
public:
    // What makes `after` out of `before`. `name` tells the user what it does: "Move Sofa". Steps with the
    // same `mergeKey`, one after the other, are one (merge): those of a handle that is being dragged. Empty:
    // never.
    EditorCommand(std::string name, const scene::Level& before, const scene::Level& after,
                  std::string mergeKey = {});

    // On the level `before`, and on `after`.
    void apply(scene::Level& level) const;
    void revert(scene::Level& level) const;

    // Takes in `next`, the step after this one. False, and nothing happens, when they are two things.
    [[nodiscard]] bool merge(const EditorCommand& next);

    // Nothing has changed.
    [[nodiscard]] bool isEmpty() const;
    [[nodiscard]] const std::string& name() const { return m_name; }
    [[nodiscard]] usize systemMemoryBytes() const;

private:
    std::string m_name;
    std::string m_mergeKey;
    // What one can edit here: cells, portals and settings are as the file has them.
    ListChange<scene::LevelModel> m_models;
    ListChange<scene::LevelNode> m_nodes;
};

} // namespace kay::editor
