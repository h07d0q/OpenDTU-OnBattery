// SPDX-License-Identifier: GPL-2.0-or-later
#include "WebApi_history.h"
#include "AsyncJson.h"
#include "EnergyHistory.h"
#include "WebApi.h"
#include "WebApi_errors.h"
#include <cstdlib>

void WebApiHistoryClass::init(AsyncWebServer& server, Scheduler& /*scheduler*/)
{
    using std::placeholders::_1;

    server.on("/api/history/status", HTTP_GET,
        static_cast<ArRequestHandlerFunction>(std::bind(&WebApiHistoryClass::onHistoryStatus, this, _1)));
    server.on("/api/history/daily", HTTP_GET,
        static_cast<ArRequestHandlerFunction>(std::bind(&WebApiHistoryClass::onHistoryDaily, this, _1)));
    server.on("/api/history/clear", HTTP_POST,
        static_cast<ArRequestHandlerFunction>(std::bind(&WebApiHistoryClass::onHistoryClear, this, _1)));
}

void WebApiHistoryClass::onHistoryStatus(AsyncWebServerRequest* request)
{
    if (!WebApi.checkCredentialsReadonly(request)) {
        return;
    }

    uint32_t rangeSec = 3600U;
    if (request->hasParam("range")) {
        long parsed = std::strtol(request->getParam("range")->value().c_str(), nullptr, 10);
        if (parsed > 0) {
            rangeSec = static_cast<uint32_t>(parsed);
        }
    }

    size_t maxPoints = 200U;
    if (request->hasParam("max_points")) {
        long parsed = std::strtol(request->getParam("max_points")->value().c_str(), nullptr, 10);
        if (parsed > 0) {
            maxPoints = static_cast<size_t>(parsed);
        }
    }

    uint32_t endTs = 0U;
    if (request->hasParam("end")) {
        unsigned long parsed = std::strtoul(request->getParam("end")->value().c_str(), nullptr, 10);
        if (parsed >= 1700000000UL) {
            endTs = static_cast<uint32_t>(parsed);
        }
    }

    AsyncJsonResponse* response = new AsyncJsonResponse();
    auto& root = response->getRoot();
    EnergyHistory.buildJson(root, rangeSec, maxPoints, endTs);

    WebApi.sendJsonResponse(request, response, __FUNCTION__, __LINE__);
}

void WebApiHistoryClass::onHistoryDaily(AsyncWebServerRequest* request)
{
    if (!WebApi.checkCredentialsReadonly(request)) {
        return;
    }

    AsyncJsonResponse* response = new AsyncJsonResponse();
    auto& root = response->getRoot();
    EnergyHistory.buildDailyJson(root);

    WebApi.sendJsonResponse(request, response, __FUNCTION__, __LINE__);
}

void WebApiHistoryClass::onHistoryClear(AsyncWebServerRequest* request)
{
    if (!WebApi.checkCredentials(request)) {
        return;
    }

    AsyncJsonResponse* response = new AsyncJsonResponse();
    JsonDocument doc;
    if (!WebApi.parseRequestData(request, response, doc)) {
        return;
    }

    auto& retMsg = response->getRoot();
    String scope = doc["scope"] | "all";

    if (scope == "curve") {
        EnergyHistory.clearCurve();
    } else if (scope == "daily") {
        EnergyHistory.clearDaily();
    } else if (scope == "date") {
        uint32_t date = doc["date"] | 0U;
        if (date < 20200101U || date > 20991231U) {
            retMsg["message"] = "Invalid date!";
            retMsg["code"] = WebApiError::GenericValueMissing;
            WebApi.sendJsonResponse(request, response, __FUNCTION__, __LINE__);
            return;
        }
        EnergyHistory.deleteDailyDate(date);
    } else {
        EnergyHistory.clearAll();
    }

    retMsg["type"] = "success";
    retMsg["message"] = "History cleared!";
    retMsg["code"] = WebApiError::GenericSuccess;

    WebApi.sendJsonResponse(request, response, __FUNCTION__, __LINE__);
}
