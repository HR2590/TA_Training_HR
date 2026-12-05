#pragma once
#include "policy_types.hpp"
#include "iso8583_parser.hpp"
#include "database.hpp"
#include <memory>

using DatabasePtr=std::unique_ptr<payment_gateway::Database>;

namespace pc
{
    class policy_check
    {
    public:
        virtual pt::Decision execute(const payment_gateway::ParsedMessage&,const DatabasePtr&)=0;
        virtual ~policy_check() = default;
    };

    class lunh_check final:public policy_check
    {
    public:
        pt::Decision execute(const payment_gateway::ParsedMessage& msg,const DatabasePtr&) override
        {
            if (!msg.present[2])
            {
                return decisions::missing_pan;
            }
                

                const auto& pan = msg.fields[2];

            if (pan.empty())
                return decisions::invalid_pan_length;
            

            int sum = 0;
            bool double_digit = false;

            for (auto it = pan.rbegin(); it != pan.rend(); ++it)
            {
                if (*it < '0' || *it > '9')
                    return decisions::invalid_pan_digits;

                int digit = *it - '0';
                if (double_digit)
                {
                    digit *= 2;
                    if (digit > 9)
                        digit -= 9;
                }

                sum += digit;
                double_digit = !double_digit;
            }

        return (sum % 10 == 0) ?decisions::allowed:decisions::invalid_pan_checksum;
        
        }
    
    };

    class amount_check final:public policy_check
    {
        public:
        pt::Decision execute(const payment_gateway::ParsedMessage& msg,const DatabasePtr&) override
        {
                constexpr std::int64_t amount_limit = 1000000;

        if (!msg.present[4])
            return decisions::missing_amount;

        const auto& field = msg.fields[4];

        if (field.find_first_not_of("0123456789")
            != std::string::npos)
        {
            return decisions::invalid_amount;
        }

        return std::stoll(field) >= amount_limit
            ? decisions::amount_exceeded
            : decisions::allowed;
        }
    };
    class de_check final:public policy_check
    {
        public:
        pt::Decision execute(const payment_gateway::ParsedMessage& msg,const DatabasePtr& db) override
        {
            const auto& merchant = msg.fields[42];

            if (!db)
                return decisions::database_error;

            try
            {
                auto query = db->prepare(
                    "SELECT 1 FROM authorized_merchants "
                    "WHERE merchant_ref = :merchant LIMIT 1");

                query.bind(pt::DE42, std::string_view(merchant));

                if (query.step())
                    return decisions::allowed;

                return  decisions::unknown_merchant;
            }
            catch (const std::exception&)
            {
                return decisions::database_error;
            }

        }
    };

}
