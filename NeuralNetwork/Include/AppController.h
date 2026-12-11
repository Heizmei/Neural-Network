#pragma once
#include "AppState.h"

void SetStatus(AppState& state, const std::string& value);
void InitializeApp(AppState& state);
void UpdateReport(SearchSession& session, const AppState& state);
bool RunSearch(SearchSession& session, AppState& state, const char* rawQuery);
void TrainFeedback(SearchSession& session, AppState& state, bool accepted);