import { useRef, type ReactNode } from "react";
import { Icon } from "./ui";

// The pictures are made by scripts/capture-help-screenshots.mjs from the app itself, filled with
// made-up accounts and emails.
const pictures = import.meta.glob("../help/*.webp", { eager: true, query: "?url", import: "default" }) as Record<string, string>;

export type HelpDestination = "clean" | "moveBack" | "accounts" | "rules" | "smart";

interface Topic {
  id: string;
  title: string;
}

const topics: Topic[] = [
  { id: "overview", title: "What Email Cleaner does" },
  { id: "getting-around", title: "Finding your way around" },
  { id: "accounts", title: "Adding your accounts" },
  { id: "master", title: "The master account and the Cleanup folder" },
  { id: "duplicates", title: "How duplicates are found" },
  { id: "smart", title: "Smart matching" },
  { id: "codes", title: "Old verification codes" },
  { id: "protect", title: "Emails to never clean" },
  { id: "folders", title: "Folders to skip" },
  { id: "rules", title: "Rules" },
  { id: "batches", title: "Batches" },
  { id: "preview", title: "Preview and Ignore" },
  { id: "clean", title: "Cleaning your mailboxes" },
  { id: "history", title: "History and Undo" },
  { id: "move-back", title: "Move back" },
  { id: "background", title: "Working in the background" },
  { id: "saving", title: "Saving your changes" },
  { id: "privacy", title: "Where your information is kept" },
  { id: "questions", title: "Common questions" },
];

function Picture(props: { name: string; caption: string; narrow?: boolean }) {
  const source = pictures[`../help/${props.name}.webp`];
  if (!source) return null;
  return (
    <figure className={props.narrow ? "help-figure narrow" : "help-figure"}>
      <img src={source} alt={props.caption} loading="lazy" />
      <figcaption>{props.caption}</figcaption>
    </figure>
  );
}

function Section(props: { id: string; children: ReactNode }) {
  const topic = topics.find((entry) => entry.id === props.id)!;
  return (
    <section className="card help-section" id={`help-${props.id}`}>
      <h2 className="card-title">{topic.title}</h2>
      {props.children}
    </section>
  );
}

export function HelpPage(props: { onOpen: (destination: HelpDestination) => void }) {
  const top = useRef<HTMLDivElement>(null);
  const goTo = (id: string) => document.getElementById(`help-${id}`)?.scrollIntoView({ behavior: "smooth", block: "start" });
  const Open = (openProps: { destination: HelpDestination; children: ReactNode }) => (
    <button type="button" className="link help-open" onClick={() => {
        document.querySelector(".content")?.scrollTo(0, 0);
        props.onOpen(openProps.destination);
      }}>
      {openProps.children} <Icon name="chevron" size={13} />
    </button>
  );

  return (
    <div className="page help" ref={top}>
      <header className="page-header">
        <div>
          <h1>Help</h1>
          <p>Everything Email Cleaner can do, one step at a time. The pictures use made-up accounts and emails.</p>
        </div>
      </header>

      <nav className="card help-contents" aria-label="Help topics">
        <h2 className="card-title">Topics</h2>
        <ol>
          {topics.map((topic) => (
            <li key={topic.id}>
              <button type="button" className="link" onClick={() => goTo(topic.id)}>
                {topic.title}
              </button>
            </li>
          ))}
        </ol>
      </nav>

      <Section id="overview">
        <p>
          If you have more than one email account, the same email often lands in several of them, or twice in the same one.
          And every sign-in code a website ever sent you is still sitting in your inbox. Email Cleaner tidies that up.
        </p>
        <ul>
          <li>It finds <strong>duplicates</strong>: the same email in different accounts or folders. One copy is kept, and the extra copies are moved out of the way.</li>
          <li>It finds <strong>old verification codes</strong>, the one-time codes that stop being useful after a few minutes, and moves them out too.</li>
          <li>It can follow <strong>rules</strong> you set up, such as "archive every newsletter from this shop".</li>
        </ul>
        <p>
          <strong>Nothing is ever deleted.</strong> Everything Email Cleaner moves goes to one folder, called <strong>Cleanup</strong> unless you
          choose another name. You look through it whenever you like and empty it yourself. Until then, any email can be put back
          exactly where it came from.
        </p>
        <Picture name="clean" caption="The Clean page, where you start a preview or a clean." />
        <p>The usual way to use it:</p>
        <ol>
          <li>Add your email accounts and pick one as the master account.</li>
          <li>Press <strong>Preview</strong> to see what would be moved, without moving anything.</li>
          <li>Tick <strong>Ignore</strong> on anything you want left alone.</li>
          <li>Press <strong>Clean mailboxes</strong> to move the rest.</li>
        </ol>
      </Section>

      <Section id="getting-around">
        <Picture name="sidebar" caption="The menu on the left." narrow />
        <ul>
          <li><strong>Clean</strong> is where you preview and clean, and see the history of past cleans.</li>
          <li><strong>Move back</strong> lists everything Email Cleaner has moved, so you can put any of it back.</li>
          <li>
            <strong>Settings</strong> opens and closes a group of pages you usually set up once: <strong>Accounts</strong>, <strong>Cleaning rules</strong> and{" "}
            <strong>Smart matching</strong>.
          </li>
          <li><strong>Help</strong> is this page.</li>
        </ul>
        <p>The bottom of the menu shows where your settings are saved on this computer.</p>
      </Section>

      <Section id="accounts">
        <p>
          Open <strong>Settings</strong>, then <strong>Accounts</strong>, and press <strong>Add account</strong>. Choose the kind of account and type the
          email address. For well-known addresses, such as Gmail, Outlook.com or Hotmail, the right kind is picked for you as you type.
        </p>
        <Picture name="accounts" caption="Accounts: your mailboxes on the left, the selected one on the right." />
        <ul>
          <li>
            <strong>Gmail</strong> (including Google Workspace) uses <strong>Sign in with Google</strong>. This is the easiest and safest way: you never type
            your Google password into Email Cleaner. Press <strong>Sign in and test</strong>, choose your account on Google's page in your browser and allow
            access.
          </li>
          <li>
            <strong>Outlook or Microsoft 365</strong> (Outlook.com, Hotmail, Live, and work or school accounts) uses <strong>Sign in with Microsoft</strong>. Press{" "}
            <strong>Sign in and test</strong>, then <strong>Open Microsoft</strong>, and type the code Email Cleaner shows you.
          </li>
          <li><strong>iCloud</strong> asks for a password that Apple creates for apps, from your Apple Account page. The link is right under the password box.</li>
          <li><strong>Other (IMAP)</strong> works with most other email providers. You need the password and, under Advanced, the name of the provider's mail server.</li>
        </ul>
        <Picture name="sign-in" caption="Signing in with Microsoft: open the page and type the code shown." />
        <p>
          Once you are signed in, the account shows <strong>Signed in</strong>, and the test shows how many folders it found. You only sign in once: the sign-in is
          saved on this computer.
        </p>
        <p>
          Outlook accounts also need the <strong>Application (client) ID</strong> in the <strong>Microsoft sign-in</strong> box at the bottom of the page. It is set up
          once, for all your Outlook accounts; the README on the project's web page explains how in five steps.
        </p>
        <Picture name="microsoft" caption="The Microsoft sign-in box, shown when you have an Outlook account." />
        <p>
          The <strong>Advanced</strong> tab has the server, port and user name. Most people never need it: leave a box empty to use the default shown in it.
          To stop cleaning an account, select it and press <strong>Remove account</strong>. Nothing in the mailbox changes.
        </p>
        <Picture name="advanced" caption="The Advanced tab of an account." />
        <Open destination="accounts">Go to Accounts</Open>
      </Section>

      <Section id="master">
        <p>
          One account is the <strong>master account</strong>. It is marked <strong>Master</strong> in the list of accounts. Turn on <strong>Master account</strong> for
          another account to make that one the master instead.
        </p>
        <ul>
          <li>When the same email is in the master account and in another account, the master account's copy is always the one that is kept.</li>
          <li>When none of the copies is in the master account, the oldest copy is kept.</li>
          <li>Everything that is moved goes to the <strong>Cleanup</strong> folder in the master account. Some pages call it the Duplicates folder: it is the same folder.</li>
        </ul>
        <p>
          You choose the folder under <strong>Cleaning rules</strong>, in <strong>Duplicates folder</strong>. Type a new name and Email Cleaner creates the folder, or
          press <strong>Choose from</strong> to pick a folder that already exists, even one inside another folder.
        </p>
        <p>
          Untick <strong>On master account</strong> if you would rather each account keep its own Cleanup folder: then every account moves its extra copies into
          a folder of that name in the same account.
        </p>
        <Picture name="duplicates" caption="Cleaning rules: the match threshold and where moved emails go." />
        <p>
          An email copied from another account into the master's Cleanup folder keeps its date and whether it was read. Because an email can't jump between
          accounts, the original goes to that account's Deleted Items. Move back brings it back from there.
        </p>
      </Section>

      <Section id="duplicates">
        <p>
          Two emails are duplicates when their <strong>text</strong> is the same, in any account or folder. The sender, subject and date don't matter, so the
          same newsletter forwarded to two addresses still counts.
        </p>
        <ul>
          <li>Emails with exactly the same text always match.</li>
          <li>
            Emails that only look alike, for example the same message with a different greeting or footer, match when enough of their words are the same.
            The <strong>Match threshold</strong> sets how much: 90% means at least nine words in ten must line up. Set it to 100% to match only emails that are
            exactly the same.
          </li>
        </ul>
        <p>In a preview, every copy that would move shows how closely it matches the copy that is kept.</p>
        <Open destination="rules">Go to Cleaning rules</Open>
      </Section>

      <Section id="smart">
        <p>
          <strong>Smart matching</strong> uses Google's Gemini to judge emails that look alike, instead of counting matching words. It is better at spotting the
          same email written slightly differently, and it double-checks which emails really are verification codes. It is off until you turn it on, and it
          needs a Gemini key: <strong>Get a key from Google AI Studio</strong> opens the page where you create one. Paste it in and save.
        </p>
        <Picture name="smart" caption="Smart matching, with the Smart match level and the Gemini key." />
        <p>
          The <strong>Smart match level</strong> keeps Gemini from being asked about every pair of emails. Emails that look alike are compared word by word first:
        </p>
        <ul>
          <li>at or above the match threshold, they are duplicates right away;</li>
          <li>between the smart match level and the threshold, Gemini decides;</li>
          <li>below the smart match level, they are not duplicates.</li>
        </ul>
        <p>Leave it empty to send every look-alike pair to Gemini.</p>
        <p>
          With smart matching on, Google receives the text of emails that look alike (without the addresses), and the sender, subject, date and text of old
          emails that might be verification codes. The page says so in the box under the key.
        </p>
        <Open destination="smart">Go to Smart matching</Open>
      </Section>

      <Section id="codes">
        <p>
          Sign-in and verification codes are only useful for a few minutes. Email Cleaner moves the ones older than the number of days you choose under{" "}
          <strong>Verification codes</strong> (7 days unless you change it).
        </p>
        <Picture name="codes" caption="Verification codes: how old a code must be before it is moved." />
        <p>
          An email counts as a verification code when its subject or text has one of the phrases under <strong>Phrases that mark a verification code</strong>,
          such as "verification code" or "one-time passcode". Add your own phrase by typing it and pressing Enter, remove one with its ×, or press{" "}
          <strong>Reset to defaults</strong>. With smart matching on, Gemini also has to agree.
        </p>
      </Section>

      <Section id="protect">
        <p>Some email should never be touched. Under <strong>Emails to never clean</strong>:</p>
        <ul>
          <li>
            <strong>Never clean flagged emails</strong> leaves alone every email you flagged in Outlook or starred in Gmail. It is on unless you turn it off. Your
            own rules still apply to flagged emails, so a rule can use the "Flagged or starred" condition on purpose.
          </li>
          <li>
            <strong>Protected senders</strong> is your list of senders whose email is never moved, by anything. Type an address, such as{" "}
            <code>boss@work.com</code>, to protect that person, or just the part after the @, such as <code>work.com</code>, to protect everyone there.
          </li>
        </ul>
        <Picture name="protect" caption="Emails to never clean: flagged emails and protected senders." />
      </Section>

      <Section id="folders">
        <p>
          Email Cleaner looks in every folder, including Sent and Drafts, except the ones listed under <strong>Folders to skip</strong>. Junk and Deleted Items are
          skipped from the start, and the Cleanup folder is always skipped.
        </p>
        <Picture name="folders" caption="Folders to skip." />
        <p>
          Add a folder by typing its name, such as <code>Archive</code>, or a folder inside another, such as <code>Archive/2019</code>, and pressing Enter.{" "}
          <strong>Reset to defaults</strong> puts the list back the way it started.
        </p>
      </Section>

      <Section id="rules">
        <p>
          Rules work like the rules in Outlook: when an email matches <strong>all</strong> of a rule's conditions, the rule's action is done. Press{" "}
          <strong>Add rule</strong> at the bottom of <strong>Cleaning rules</strong>, give it a name, and choose:
        </p>
        <ul>
          <li>
            <strong>When all of these are true</strong>: the sender, To or Cc, subject or text contains some words; the email is older than a number of days; it has
            attachments; or it is flagged or starred. Separate several words with commas to match any of them.
          </li>
          <li><strong>In these accounts</strong>: all accounts, or only the ones you tick.</li>
          <li>
            <strong>Then</strong>: move it to a folder, delete it (which only moves it to Deleted Items), archive it, or mark it as junk. The email stays in its own
            account.
          </li>
          <li><strong>Stop checking other rules</strong>: once this rule matches an email, the rules below it are skipped for that email.</li>
        </ul>
        <Picture name="rules" caption="A rule opened for editing, after pressing Test." />
        <p>
          Press <strong>Test</strong> to see how many emails from the last four weeks a rule would catch, with a few examples. Testing changes nothing. Rules are
          checked from top to bottom: drag a rule by its ⋮⋮ handle to change the order, and use its switch to turn it off for a while without removing it.
        </p>
        <p>Rules run during Preview and Clean, and what they catch can be ignored or moved back like everything else.</p>
      </Section>

      <Section id="batches">
        <p>
          Email Cleaner works back from today one period at a time, so the first results show up within moments even in a mailbox with years of email. Choose
          the period under <strong>Batches</strong>: a day, a week (the usual choice) or a month. Duplicates are only matched within the same period.
        </p>
        <Picture name="batches" caption="Batches: the period and how many results show on each page." />
        <p><strong>Results per page</strong> sets how many results show at a time in a preview.</p>
      </Section>

      <Section id="preview">
        <p>
          On the <strong>Clean</strong> page, press <strong>Preview</strong> to see what a clean would move, without moving anything. Results appear as each period is
          checked, and the panel shows what Email Cleaner is reading right now.
        </p>
        <Picture name="preview-running" caption="A preview at work." />
        <p>
          Each result shows the accounts involved, the first lines of the email, and every copy: the one marked <strong>Kept</strong> stays, the ones marked{" "}
          <strong>Moves</strong> go to Cleanup.
        </p>
        <Picture name="preview-results" caption="Results of a preview: a group of duplicates and an old verification code." />
        <p>
          Tick <strong>Ignore</strong> under anything you want left where it is. Ignored duplicates are never treated as duplicates again, an ignored code is never
          moved, and an ignored rule match is never handled by that rule again. Untick it to change your mind.
        </p>
        <p>
          When you are happy, press <strong>Move</strong> at the top of the results to move everything found that is not ignored. You can do this even while the preview
          is still going. If you press <strong>Clean mailboxes</strong> soon after a preview of the same mail, it moves what the preview found without reading all
          your email again.
        </p>
      </Section>

      <Section id="clean">
        <p>
          <strong>Clean mailboxes</strong> finds and moves in one go. Use <strong>Check mail from</strong> to choose how far back it looks: today, the last 7 days,
          the last month, or all your email.
        </p>
        <ul>
          <li>Periods that were already cleaned are skipped next time, so later cleans are quick. Today is always checked again.</li>
          <li><strong>Pause</strong> stops once the current period is done. The next preview or clean carries on from there.</li>
          <li><strong>Start over</strong>, next to History, makes Email Cleaner forget what it already cleaned, so the next run checks everything again.</li>
          <li><strong>Show activity</strong> lists, line by line, what Email Cleaner did.</li>
        </ul>
        <Picture name="cleaned" caption="A finished clean." />
      </Section>

      <Section id="history">
        <p>
          The <strong>History</strong> list at the bottom of the Clean page shows every past clean and how many emails it moved. Press <strong>Undo</strong> to put all
          of that clean's emails back where they came from. A clean that has been fully put back shows <strong>Undone</strong>.
        </p>
        <Picture name="history" caption="History, with Undo for each clean." />
        <Open destination="clean">Go to Clean</Open>
      </Section>

      <Section id="move-back">
        <p>
          <strong>Move back</strong> lists every email Email Cleaner moved that is still in Cleanup, newest first, with where it came from and why it was moved
          (Duplicate, Old code or Rule). Search by subject, sender, account or folder, tick the emails you want, and press <strong>Move back</strong>. They go back
          to the same account and folder.
        </p>
        <Picture name="move-back" caption="Move back: choose emails and put them back where they came from." />
        <p>Anything you already deleted from Cleanup can't come back, and is simply skipped.</p>
        <Open destination="moveBack">Go to Move back</Open>
      </Section>

      <Section id="background">
        <p>
          Previews and cleans keep going in the background, even if you close the Email Cleaner window. Open the app again and the Clean page picks up where the
          work is, with all its results. The background helper stops by itself after half an hour with nothing to do, and nothing is added to the programs that
          start with your computer.
        </p>
        <p>While a preview or clean is running, wait for it or pause it before using Move back.</p>
      </Section>

      <Section id="saving">
        <p>
          Changes in Settings are not used until you save them. A bar appears at the bottom of the window whenever something has changed: press{" "}
          <strong>Save changes</strong> to keep them, or <strong>Discard</strong> to go back. If something is missing, such as an account's email address, the bar
          says what to fix first.
        </p>
        <Picture name="save-bar" caption="The bar at the bottom shows unsaved changes." />
      </Section>

      <Section id="privacy">
        <ul>
          <li>Your settings are kept in a file on this computer. The bottom of the menu shows where.</li>
          <li>Passwords, sign-ins and your Gemini key are kept in a separate file that only your user account on this computer can read, never in the settings file.</li>
          <li>Email Cleaner talks directly to your email providers. Nothing goes anywhere else, except to Google's Gemini when you turn smart matching on.</li>
          <li>Email Cleaner works the same way on a Mac, on Windows and on Linux.</li>
        </ul>
      </Section>

      <Section id="questions">
        <dl className="help-questions">
          <dt>Does Email Cleaner delete my email?</dt>
          <dd>No. It only moves email into the Cleanup folder (or, for the original of a copy from another account, Deleted Items). You empty Cleanup yourself.</dd>
          <dt>I moved something by mistake.</dt>
          <dd>Use Move back for a few emails, or Undo in History for a whole clean.</dd>
          <dt>An email keeps getting moved that I want to keep.</dt>
          <dd>Tick Ignore on it in a preview, flag or star it, or add its sender to Protected senders.</dd>
          <dt>The Clean buttons are greyed out.</dt>
          <dd>Save your changes first, or fix what the bar at the bottom mentions. You also need at least one account.</dd>
          <dt>An account stopped connecting.</dt>
          <dd>Open it under Accounts and press Sign in and test (or Test connection) to sign in again.</dd>
        </dl>
        <button type="button" className="link" onClick={() => top.current?.scrollIntoView({ behavior: "smooth" })}>
          Back to the top
        </button>
      </Section>
    </div>
  );
}
