# LoomPulse (web version)

Every loom stop seen, every cause known. LEAP Hackathon 2026-27, Problem 3 (Smart Manufacturing).
One HTML file: Operator, Andon, Owner, Units, Orders, Waste, Weavers, Kaizen and Setup screens. Works on phone, laptop and TV, in Kannada, Hindi, Tamil, Telugu and English.
Optional loom sensor (ESP32, about ₹500 a loom) in `sensor/`.

AI-assisted code: generated with Claude, labelled as such for the 35% AI rule.

## Run

    python3 -m http.server 8000

Then open port 8000. Or push to GitHub Pages as before.

Without any setup, data is saved on each device only (as in version 1). The demo unit fills itself with 4 weeks of simulated data.

## Turn on live sharing (about 10 minutes, free)

With live sharing, an operator's STOP shows on the Andon TV and the owner's phone within a second.

1. Go to https://console.firebase.google.com and click **Create a project**. Any name, e.g. `loompulse`. Google Analytics is not needed.
2. In the left menu, open **Build > Realtime Database > Create database**. Choose the **Singapore (asia-southeast1)** location, which is closest to India. Start in **locked mode**.
3. Open the **Rules** tab, paste the rules below and click **Publish**.
4. Open **Project settings** (gear icon) > **Your apps** > the **</>** (Web) button. Register an app (no hosting needed). Copy the `firebaseConfig` object it shows.
5. In `index.html`, find `const FIREBASE = null;` near the top of the script and replace `null` with that object, for example:

```js
const FIREBASE = {
  apiKey: "AIza...",
  authDomain: "loompulse-xxxx.firebaseapp.com",
  databaseURL: "https://loompulse-xxxx-default-rtdb.asia-southeast1.firebasedatabase.app",
  projectId: "loompulse-xxxx",
  appId: "1:...:web:..."
};
```

Make sure `databaseURL` is included. These settings are not secret; Firebase web apps always ship them in the page.

6. Push to GitHub. The top line of the page should now say **● live, shared with every phone on this link**.

### Database rules

```json
{
  "rules": {
    "units": {
      "$unit": {
        ".read": true,
        ".write": true,
        "stops": { ".indexOn": ["start"], "$id": { ".validate": "newData.child('loom').isNumber() && newData.child('loom').val() >= 1 && newData.child('loom').val() <= 400 && newData.child('start').isNumber()" } },
        "sensors": { "$loom": { ".validate": "newData.child('at').isNumber()" } },
        "contacts": { "$role": { ".validate": "newData.isString() && newData.val().matches(/^[0-9]+$/) && newData.val().length >= 11 && newData.val().length <= 15" } }
      }
    },
    "summaries": { ".read": true, "$unit": { ".write": true } }
  }
}
```

These rules check that the data has the right shape, but anyone with the link can read and change a unit's data. For a hackathon demo that is fine. Before real use, add Firebase Authentication (phone OTP) and limit writes to signed-in staff.

## Units and loom count

Set the unit's name, number of looms (1 to 400), sarees per loom per day and sale value per saree in **Setup > Unit settings**.

Each weaving unit gets its own link: add `?unit=name` to the address, e.g. `.../LoomPulse/?unit=kanchi-silks-1`. Use letters, numbers and dashes. A new unit starts empty. Three sample units have simulated data: the 12-loom demo (no `?unit=`), `?unit=ksic-mysuru` (229 looms) and `?unit=ksic-channapatna` (50 looms), matching KSIC's numbers in the problem statement.

## All-units view (KSIC, Sericulture Dept, loom makers)

The **Units** tab lists every unit: looms, how many are stopped now, running % and sarees lost a day over 7 days, top cause and sensors online. It compares the sarees the stops cost with the extra sarees needed a day (600 for KSIC, editable), shows the losses by cause across all units, and lists the looms with the most machine-fault hours, which loom makers can use to plan upgrades. With live sharing, each unit sends a small summary every couple of minutes while any of its screens is open. Without it, the tab lists only the units opened on that device.

## Loom sensor

`sensor/loompulse_sensor.ino` is firmware for an ESP32 board with a clip-on SCT-013-030 current sensor around one wire of the loom motor's supply. Nothing is wired into the loom's controls. Parts, wiring and setup steps are at the top of the file. The sensor writes stops and running time straight to the same database, and sends a heartbeat every minute.

- On a loom with a working sensor, the Operator screen hides the big STOP and START buttons and only asks for the reason. Small buttons remain for stops the sensor misses.
- If a sensor goes quiet for 3 minutes, the Andon board raises a "sensor offline" alert for maintenance, and operators use STOP and START by hand.
- The Owner screen says how many looms are measured by sensors and how many by operator taps.
- **Setup > Test without hardware** writes exactly what a sensor writes, for demos.

The firmware has not been compiled or run on hardware yet. Calibrate `RUN_AMPS` per loom with the Serial Monitor. Print the QR stickers from that unit's Setup screen, so each sticker opens the right unit and loom.

## Orders and capacity (Orders tab)

Add local clients and buyers (name, town, WhatsApp number, what they buy), then their orders with a due date. The tab works out capacity from one loom to the whole unit to all units: planned sarees per loom × the real running rate of the last 7 days. It shows when each order will be ready and marks late orders with how many more sarees a day would make them on time. **Update client** opens WhatsApp with the ready-by date for the client.

## Waste and recovery (Waste tab)

Log yarn ends, warp thrums, weft left on pirns, zari scrap, defective sarees and packing, by loom, and where each goes: reused, mended and sold, sold to a buyer, or thrown away. The tab shows:

- money added to the bottom line, and money still thrown away that could be earned
- the waste to eliminate first, with reuse and sale tips and your local buyers
- which looms waste the most yarn, next to their thread breaks
- an environment report (waste per saree, value recovered, landfill, power-cut hours) to copy for buyers or the Sericulture Dept

All ₹ rates are examples. Set your own under **Rates used for the ₹ figures**.

## Weaver earnings (Weavers tab)

Add the weaver's name to each end-of-shift saree count in Setup. Each weaver can pick their name and see, in their language, sarees woven, pay, bonus and total for the month. The bonus is a share (20% by default) of the money the unit recovered from waste, split by sarees woven. Pay rate and bonus share are set in **Setup > Unit settings**; the defaults are examples.

## Languages

Pick ಕನ್ನಡ, हिन्दी, தமிழ், తెలుగు or English at the top right. The Operator and Weavers screens and QR stickers show that language next to English, and the reason-typing box understands reasons typed in all five. Owner and KSIC screens stay in English.

## Scale

- Live mode downloads only the last 35 days of stops, so a unit with years of history opens as fast as a new one. Older stops stay in the database for export.
- Without live sharing, each device keeps 120 days of closed stops.
- Each unit sends a small summary (capacity, orders, waste recovered, losses) for the Units tab, so the KSIC view never downloads every unit's data.

## Andon TV mode

Open the Andon tab on a TV or old laptop and tap **TV mode**. The board goes full screen with large tiles and a clock. New stops flash and beep twice; a new urgent alert (stop of 30 min or more, or a missed START) beeps three times. The screen is kept awake where the browser allows it. Tap **Exit TV** or press Esc to leave.

## WhatsApp alerts

In Setup, enter the phone numbers for the supervisor, yarn store, maintenance, electrician, design master, quality checker and owner. Each Andon alert then shows a button for the right person, such as **WhatsApp Yarn store** for a yarn stop. The button opens WhatsApp with the message ready, and the person on duty taps Send.

Sending automatically, with no tap, needs the WhatsApp Business Cloud API, a Meta business account and a small server (for example a Firebase Cloud Function), because the API key must not be in a public web page.

## Known limits

- If a phone goes offline, its taps sync when the network returns, as long as the page stays open. If the page is reloaded while offline, taps made since going offline are lost.
- The page still loads its font and QR library from the internet.
- The software cannot make old looms quieter or their controls easier to use. It shows which looms to upgrade first, and the sensor adds stop records to analog looms without changing them.
