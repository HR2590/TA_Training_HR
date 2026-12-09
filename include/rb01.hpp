
#pragma once
#include <string>
#include "iso8583_parser.hpp"

using pm=payment_gateway::ParsedMessage;

class rb01
{
public:
static std::string check_expiration(const pm& request,int receipt_year);
private:
static bool valid_date(int year, int month, int day);
static bool digits(const std::string& s);
static bool is_applicable(const pm& request);
};
