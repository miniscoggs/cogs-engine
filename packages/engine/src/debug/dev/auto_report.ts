// Saves a report by itself whenever the rules throw something new. Imported by a game's debug entry.

import { appHooks } from "../../app/hooks";
import { failureError, saveReport } from "../../app/report";

const REPORTS_A_SESSION = 5; // a game that keeps failing must not fill the disk

appHooks.started.push((app) => {
    const reported = new Set<string>(); // by message
    app.host.listen({
        rejected: (failure) => {
            if (reported.has(failure.error) || reported.size >= REPORTS_A_SESSION) {
                return;
            }
            reported.add(failure.error);
            const name = saveReport(app, "rules error", failureError(failure));
            if (name !== undefined) {
                const text = cogs_native.storage_read(name) ?? "";
                cogs_native.log(`cogs-debug: report saved ${name} (${tostring(text.length)} bytes)`);
            }
        },
    });
});
