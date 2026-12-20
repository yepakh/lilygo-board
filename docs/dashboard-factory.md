# Dashboard factory

## Start here

Open the LilyGo repository in Codex and say what dashboard you want to create.
For example: "Create a weather dashboard for my board."

The agent coordinates the work from your idea to a working dashboard on your
LilyGo e-paper board. You make decisions about what you want to see and approve
the results. The agent handles implementation, GitHub, the simulator and the
Firmware Manager.

## Agent workflow

Follow this workflow for every new dashboard. Use the project's development
rules and the feature-development workflow for requirements, GitHub issue,
implementation and independent review. The dashboard-specific steps below
extend that workflow through the simulator and physical board.

Keep one GitHub issue, one feature worktree and one PR for the dashboard.
On resume, use the issue, PR and recorded approvals to find the first incomplete
step. Reuse the same PR for subsequent changes.

### 1. Adapt to the user

Use the technical comfort level already stated by the user. If it is unknown,
start by asking and offer three simple choices.

- **Non-technical** — ask only about the desired experience and preferences.
  Research technical questions, recommend sensible defaults, handle tools and
  translate constraints into everyday language.
- **Some technical knowledge** — explain relevant trade-offs in plain language
  and invite preferences about implementation when useful.
- **Developer** — discuss architecture, data sources, testing and implementation
  details where those decisions matter.

Ask in the user's preferred language. Use small rounds of questions and suggest
defaults. Even when the user has limited technical knowledge, they must be able
to decide what appears on the dashboard and how it should behave.

**Complete when** the user has indicated their technical comfort level.

### 2. Agree on requirements and UI

Find out what the user wants to see, when they want it refreshed, how buttons
should behave, what settings they need and what should happen when data is
missing or outdated. Research existing app patterns, data availability and
board constraints before recommending an approach.

Propose a visual layout for the 960 × 540 grayscale display. Show a picture or
mockup with realistic example content, legible text, spacing and the intended
screen arrangement. Include additional screen states when they matter. Before showing the layout, render it at the board resolution and check
alignment, text fit and clipping with realistic data. Ask the user what they
would change and revise the proposal until they are satisfied.

Summarize the agreed requirements, proposed UI, configuration, acceptance
criteria and test scope. Include the plan to make the new app usable in the
simulator. Use everyday language for a non-technical user's review.

Obtain explicit approval of both the requirements and the visual layout.
Record the approved specification, layout and acceptance criteria in a GitHub
issue. Record any later approved changes in that same issue.

**Complete when** the user has approved both requirements and UI and the issue
records the approved specification.

### 3. Implement and independently review

Create an isolated worktree from the agreed base. Delegate implementation to a
development subagent, using GPT-6 Luna by default and GPT-6.1 Terra for tasks
that depend heavily on visual reasoning or computer use. Give the developer
the approved issue, branch, project rules and acceptance criteria.

The developer implements the app, its simulator integration, tests and firmware
manifest, runs the affected checks and builds, commits and pushes, then opens a
linked draft PR. Follow the [Arduino skill](../.agents/skills/lilygo-arduino/SKILL.md)
and any other applicable project skills.

Have an independent reviewer review the PR against the approved specification,
project standards, correctness and tests. The reviewer must publish findings
and a verdict on GitHub. Give the developer the findings to fix on the same PR,
then run another independent review. Repeat until the reviewer records PASS
for the current PR head, blocking findings are cleared and applicable checks pass.

**Complete when** the current PR head has a verified independent PASS and
successful required checks. A later commit requires renewed review.

### 4. Try the dashboard in the simulator

Build and open the simulator from the reviewed checkout. Use the dashboard's
real renderer where possible, with realistic sample data and relevant edge
cases. The existing [simulator](../simulator/README.md) previews the transit
dashboard. Extend it to support the new app as part of implementation when needed.

Let the user see and interact with the dashboard, including relevant buttons,
sample data, loading or offline states, and alternate screen states. Explain
what physical-board behavior remains to be tested.

Ask whether the user approves the result or wants changes. Route requested
changes through implementation and independent review again, renewing
requirements or UI approval if the approved design changes. Rebuild and show
the updated simulator.

**Complete when** the user explicitly approves the simulated dashboard at the
current reviewed revision.

### 5. Upload and apply in Firmware Manager

Tell the user which board or shared Firmware Manager selection will be affected.
Ask for simulator approval and authorization to install the approved dashboard
on that target. The agent then performs the authorized delivery.

- Build the approved application revision using the compatible board and OTA
  settings. Create or verify its manifest, preview, description, configuration
  template and suitable defaults.
- Determine the target manager and its current application deployment, retaining
  the information required to restore the previous working dashboard if needed.
- Upload the application with the
  [manifest uploader](../service/README.md#upload-a-manifest). Use a distinct
  firmware name for a new dashboard, because replacing a selected firmware
  binary can automatically activate it.
- Apply the correct firmware ID, current revision and agreed configuration
  through the [Firmware Manager API](../service/README.md#http-api).
  Keep Wi-Fi credentials in board setup and sensitive settings out of GitHub.
- Verify that the manager selected the intended application and deployment.
  Record the build commit, image identity and deployment ID in the PR.

Handle recoverable connection and upload errors. Ask for the manager address or
access only if it cannot be discovered. The user should not need to operate
the Firmware Manager website. If deployment fails, explain the issue, recover
the previous working selection when authorized, and retry after resolving it.

**Complete when** the approved application is uploaded, applied and its
selection is verified. The manager's selection alone cannot verify installation
on the board.

### 6. Try on the physical board and finalize

Ask the user to press and release the right-most button (RST) on the board,
wait for the update, then describe or photograph the screen. Ask them to test
the agreed interactions and share any feedback in everyday language.

If the board displays the previous app or fails to start the dashboard, check
the deployment and updater behavior, diagnose the problem and recover as
needed. Route code changes through implementation, independent review,
simulator approval and authorized deployment again.

When the user is satisfied, ask for final board approval. Verify the PR still
has the reviewed revision, that required checks and blocking review threads
are clear, and that the approved build matches it. Mark the PR ready for the
user to merge. After their merge, verify GitHub reports it merged, finalize the
issue and give the user a short summary of the working dashboard.

**Complete when** the user has approved the physical dashboard, the PR is
merged with their authorization, and the issue records the outcome.

## Improve the factory while using it

Use the weather dashboard as the first pilot. Begin with this workflow and
record friction observed during each step. After each stage, adjust the relevant
guideline, reusable tool or project documentation where the pilot reveals a
gap. Keep the approved dashboard requirements distinct from the reusable process.

Capture repeatable commands in the appropriate project guide, automate repeated
mechanical work when useful, and verify improvements during the pilot. At the end,
review whether a first-time non-technical user could give Codex an idea and
reach a working dashboard using the updated guidance.

The weather pilot showed why the simulator should render the same code as the
board. Generate the preview from that renderer and check the actual 960 × 540
output with long labels, negative values, 100% and missing data. Review the
saved-offline and no-cache screens alongside the normal view. A mockup alone
cannot verify font fit, and simulator approval cannot verify sleep or timing.

When a provider returns local timestamps, check its daylight-saving behavior
before choosing a time representation. Test repeated hours and date rollover.
Keep the last successful timestamp and location with the cached forecast.
Record the exact build command, image size and simulator launch command in the
PR so the next dashboard can reuse the same checks.
