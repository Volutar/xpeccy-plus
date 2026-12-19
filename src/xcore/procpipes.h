#pragma once

class QProcess;

// Before start(): on Windows the child inherits only its std channels, not our open files (no-op elsewhere)
void proc_pipes_only(QProcess* p);
