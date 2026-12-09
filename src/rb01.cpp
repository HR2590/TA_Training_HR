
#include "rb01.hpp"
#include "iso8583_parser.hpp"
#include "session.hpp"

using pm=payment_gateway::ParsedMessage;


bool rb01::digits(const std::string& s)
{
    return !s.empty() && std::all_of(s.begin(), s.end(),[](unsigned char c) {return c >= '0' && c <= '9';});
}

bool rb01::valid_date(int year, int month, int day)
{
    try {
            boost::gregorian::date date(
            static_cast<unsigned short>(year),
            static_cast<unsigned short>(month),
            static_cast<unsigned short>(day)
        );
        return true;
    }
    catch (const std::out_of_range&) {
        return false;
    }
}


std::string rb01::check_expiration(const pm& request, int receipt_year)
{
    //R1. For an in-scope request, DE13 (local transaction date, MMDD) must be present and valid. 
    //DE14 (expiration date, YYMM) must contain four digits and a month from 01 to 12.
    
    //R1.2: DE13 Presence
    if (!is_applicable(request))return "";

    if (!request.present[13]) return "30";

  
    const std::string& de13 = request.fields[13];
    const std::string& de14 = request.fields[14];

    //R1.1.1: DE13 Validation
    if (!digits(de13) || de13.size() != 4)return "30";

    int month_de13 = std::stoi(de13.substr(0, 2));
    int day_de13   = std::stoi(de13.substr(2, 2));

    //Local Date YY MM DD
    if (!valid_date(receipt_year, month_de13, day_de13))return "30";

    //R1.2.1: DE14 Validation  Expiration Date
    if (!digits(de14) || de14.size() != 4)return "30";

    int year_de14  = 2000 + std::stoi(de14.substr(0, 2));
    int month_de14 = std::stoi(de14.substr(2, 2));

    if (month_de14 < 1 || month_de14 > 12) return "30";

   
    //R2. Expiration Check: For this lab, interpret the transaction year as the UTC calendar year at gateway receipt, and expiration years as 2000-2099. 
    //DE13 must represent a real calendar date in that year. Cross-year delayed transactions are outside the lab scope.

    //R3. A card remains valid through the last day of its expiration month. 
    //A transaction dated after that month must be rejected locally with the corresponding response MTI and DE39 = 54 (expired card).
    if (receipt_year > year_de14 ||(receipt_year == year_de14 &&month_de13 > month_de14))return "54";
    

    return "";
}

bool rb01::is_applicable(const pm& request)
    {

        //Defensive Programming
        //if (request.mti.size() != 4)
          //  return false;

        // Requests without DE14 are exempt
        if (!request.present[14])
            return false;

        // Exclude responses and advice
        if (request.mti[2] != '0')
            return false;

        // Exclude reversals
        if (request.mti[1] == '4')
            return false;

        // Exclude network management
        if (request.mti[1] == '8')
            return false;

        return true;
    }