
#include "policy_engine.hpp"
#include "policy_types.hpp"
#include "policy_check.hpp"
#include "database.hpp"
#include <memory>

using RulePtr = std::unique_ptr<pc::policy_check>;
using DatabasePtr=std::unique_ptr<payment_gateway::Database>;
namespace pe{


    pe::policy_engine::policy_engine()
    {
      rules.resize(3);

       rules[0]=std::make_unique<pc::amount_check>();
       rules[1]=std::make_unique<pc::lunh_check>();
       rules[2]=std::make_unique<pc::de_check>();

    }
    pt::Decision pe::policy_engine::policies_check(const payment_gateway::ParsedMessage& msg,const DatabasePtr& db)
    {
        pt::Decision result;
        for(const auto& rule : rules)
        {
            result=rule->execute(msg,db);
            if(result.result!=pt::PolicyResult::Allow) break;
        }
        return result;
    };



}
