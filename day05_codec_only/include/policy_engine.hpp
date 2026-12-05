#pragma once

#include<vector>
#include "policy_types.hpp"
#include "policy_check.hpp"
#include "iso8583_parser.hpp"
#include "database.hpp"
#include <memory>

using RulePtr = std::unique_ptr<pc::policy_check>;
using DatabasePtr=std::unique_ptr<payment_gateway::Database>;

namespace pe
{
    

    class policy_engine
    {
        std::vector<RulePtr> rules;
    //Rule of Zero
    public:
        policy_engine();
        pt::Decision policies_check(const payment_gateway::ParsedMessage&,const DatabasePtr&);
    };

}



