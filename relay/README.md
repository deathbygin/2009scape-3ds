# The feedback relay

The app has an App Feedback page where players report a problem or ask for a feature. What they send becomes an issue in the repository of their version: `2009scape-3ds`, or `2009scape-O3DS` when the version ends in `-o3d`. One relay serves both. The app can't post to GitHub by itself: that needs a key, and anyone could take a key out of the app. So the app sends the form to this relay, and only the relay has the key.

The relay is one file, [worker.js](worker.js), that runs as a free Cloudflare Worker. The issues are posted by a GitHub App, so they show up under that app's own name with a "bot" label.

Players' addresses are never stored. To count how much one connection sends in a day, the relay keeps a scrambled code that changes daily, and deletes it after about two days.

## Setting it up

You need a GitHub App, a Cloudflare account, and about 20 minutes.

### 1. The GitHub App

1. On GitHub, open Settings, Developer settings, GitHub Apps, then New GitHub App.
2. Name: for example `2009scape 3DS Feedback`. Players see this name on each issue. Homepage URL: the address of this repository.
3. Under Webhook, untick Active.
4. Under Repository permissions, set Issues to Read and write. Leave everything else as it is.
5. Under "Where can this GitHub App be installed?", choose Only on this account. Press Create GitHub App.
6. Write down the App ID at the top of the page.
7. Further down, press Generate a private key. A `.pem` file downloads. Treat it like a password: never put it in the repository or send it to anyone.
8. On the left, open Install App and press Install. Choose Only select repositories, and pick `2009scape-3ds` and `2009scape-O3DS`.

### 2. The Worker

1. In the Cloudflare dashboard, open Workers & Pages. The first time, it asks for a subdomain. Everyone can see it, since it becomes part of the relay's address, so don't use your name. You can change it later.
2. Press Create application, choose Start with Hello World, name it `feedback`, and press Deploy.
3. Press Edit code. Delete what is there, paste in all of [worker.js](worker.js), and press Deploy.

### 3. The database for the limits

1. Open D1 SQL database in the dashboard, press Create Database, and name it `feedback`. It can stay empty.
2. Go back to the Worker's Overview. In the Bindings box, press the + next to Add a binding, choose D1 database, type `DB` as the variable name, pick `feedback`, and add it. The name has to be in capitals: with `db`, every report fails with `broken`.

### 4. The key

In the Worker, open Settings, then Variables and Secrets, and add these:

| Type | Name | Value |
| --- | --- | --- |
| Text | `GITHUB_APP_ID` | the App ID |
| Secret | `GITHUB_KEY` | everything in the `.pem` file, including the BEGIN and END lines |

Press Deploy. Then delete the `.pem` file from your computer. If you ever need a key again, make a new one on GitHub.

### 5. The app

Open the relay's address in a browser. It should say `{"feedback":"2009scape 3DS","open":true}`.

Put the address in `FEEDBACK_URL` in [app/source/feedback.inc](../app/source/feedback.inc) and build the app. While it is empty, the app has no feedback buttons.

## Running it

These are optional, and go in Variables and Secrets as Text:

| Name | What it does |
| --- | --- |
| `CLOSED` | `yes` stops taking feedback. The app tells players that the form is switched off |
| `WAIT_MINUTES` | How long one connection has to wait before it can send again. 10 if not set |
| `PER_PLAYER` | How many one connection can send in a day. 5 if not set |
| `PER_DAY` | How many everyone together can send in a day. 40 if not set |
| `GITHUB_REPO` | Where the issues go. `deathbygin/2009scape-3ds` if not set |
| `GITHUB_REPO_O3D` | Where those of the Old 3DS version go. `deathbygin/2009scape-O3DS` if not set |

If something doesn't arrive, the Worker's Logs show why. Someone determined can still send junk up to the daily limit, because the address can be read out of the app. If that happens, set `CLOSED`.

## Testing

With Node.js 24:

- `node relay/test.mjs` tests the relay with a pretend GitHub.
- `node relay/local.mjs` runs it on your computer and prints the issues. The app's own test (focus `feedback`) uses the address in `3ds/rs3ds/autotest_feedback.txt`.
