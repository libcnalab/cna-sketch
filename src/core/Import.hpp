// SPDX-License-Identifier: MIT
#pragma once

#include "core/Model.hpp"

namespace sketch
{
    /// Brings content of one model into another, or copies it within one: a component is there once however often it is
    /// used, every group has a content of its own.
    class Importer
    {
    public:
        Importer(Model& to, const Model& from) : to_(to), from_(from), sameModel_(&to == &from) {}
        /// Makes everything that @p content refers to refer to the target model. @return whether anything changed
        bool adopt(Definition& content);
        /// The counterpart of a definition of the source.
        [[nodiscard]] Id definition(Id id);

    private:
        [[nodiscard]] Id material(Id id);
        [[nodiscard]] Id layer(Id id);
        Model& to_;
        const Model& from_;
        bool sameModel_;
        std::map<Id, Id> definitions_, materials_, layers_;
    };
}
