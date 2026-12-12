import { openExternal, type BrowserSignIn } from "../engine";
import { Icon } from "./ui";

// Shown while the engine waits for a browser sign-in.
export function SignInCard(props: { signIn: BrowserSignIn; waitingText: string }) {
  const { signIn } = props;
  return (
    <div className="device-sign-in">
      <div>
        <div className="device-sign-in-title">Finish signing in with {signIn.provider}</div>
        <div className="field-hint">
          {signIn.code
            ? "Open the Microsoft page and enter this code. "
            : "A Google sign-in page opened in your browser. Choose the account and allow access. "}
          {props.waitingText}
        </div>
      </div>
      {signIn.code && <code className="device-code">{signIn.code}</code>}
      <button type="button" className="button primary" onClick={() => openExternal(signIn.url)}>
        {signIn.code ? "Open Microsoft" : "Open the page again"} <Icon name="external" size={16} />
      </button>
    </div>
  );
}
