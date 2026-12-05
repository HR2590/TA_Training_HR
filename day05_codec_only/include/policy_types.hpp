
#pragma once

#include<iostream>


namespace pt{

    const std::string DE42=":merchant";

    enum class PolicyResult
    {
        Allow=0,
        Decline,
        TechnicalError
    };
    
    struct Decision {
        PolicyResult result;
        std::string reason;      // e.g. "amount_limit"
        std::string response;    // e.g. "61" when rejected
        
    };


}

namespace decisions
    {

        using PR = pt::PolicyResult;
        using Decision=pt::Decision;

        inline const Decision allowed{
            PR::Allow, "Policy passed", ""
        };

        inline const Decision missing_pan{
            PR::TechnicalError, "Missing DE2", "30"
        };

        inline const Decision invalid_pan_length{
            PR::Decline, "Invalid PAN length", "14"
        };

        inline const Decision invalid_pan_digits{
            PR::Decline, "Invalid PAN digits", "14"
        };

        inline const Decision invalid_pan_checksum{
            PR::Decline, "Invalid PAN checksum", "14"
        };

        inline const Decision missing_amount{
            PR::TechnicalError, "Missing DE4", "30"
        };

        inline const Decision invalid_amount{
            PR::TechnicalError, "Invalid amount format", "30"
        };

        inline const Decision amount_exceeded{
            PR::Decline, "Amount limit exceeded", "61"
        };

        inline const Decision missing_merchant{
            PR::TechnicalError, "Missing DE42", "30"
        };

        inline const Decision invalid_merchant_format{
            PR::TechnicalError, "Invalid merchant format", "30"
        };

        inline const Decision unknown_merchant{
            PR::Decline, "Merchant not registered", "03"
        };

        inline const Decision database_error{
            PR::TechnicalError, "Database error", "96"
        };
    }




    

