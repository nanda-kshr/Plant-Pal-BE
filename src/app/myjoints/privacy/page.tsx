import React from "react";

export default function PrivacyPage() {
  return (
    <div className="p-8 max-w-4xl mx-auto prose prose-invert">
      <h1>Privacy Policy — Saveetha Cardio App</h1>
      <p>
        Saveetha Cardio App is a clinical communication platform provided as a service by Saveetha Hospital to facilitate secure ECG image sharing and professional communication between registered clinical doctors and duty doctors. We are committed to protecting the privacy and security of personal and medical data handled through this application.
      </p>

      <h2>1. Information We Collect</h2>
      <p>The App collects and processes the following types of information:</p>
      <h3>a. User Information</h3>
      <ul>
        <li>Name</li>
        <li>Email address</li>
        <li>Phone number</li>
        <li>Professional role (clinical doctor / duty doctor / admin)</li>
        <li>Login credentials (encrypted)</li>
      </ul>
      <h3>b. Medical and Health Data</h3>
      <ul>
        <li>ECG images uploaded by clinical doctors</li>
        <li>Clinical notes and observations</li>
        <li>Date and time of submissions and reviews</li>
      </ul>
      <h3>c. Device and Usage Data</h3>
      <ul>
        <li>Device type and operating system</li>
        <li>App usage logs (for security and performance monitoring)</li>
      </ul>

      <h2>2. Purpose of Data Collection</h2>
      <p>Data collected through Saveetha Cardio is used solely for the following purposes:</p>
      <ul>
        <li>To enable secure sharing of ECG images between authorized medical professionals</li>
        <li>To facilitate professional advisory communication between clinical doctors and duty doctors</li>
        <li>To maintain audit logs for medical and legal accountability</li>
        <li>To improve app functionality and security</li>
      </ul>
      <p>The App does not perform automated diagnosis or medical decision-making.</p>

      <h2>3. Consent</h2>
      <p>
        Before uploading any ECG image or related clinical data, users are required to explicitly confirm consent within the App. By providing consent, users acknowledge that:
      </p>
      <ul>
        <li>Duty doctor availability may vary</li>
        <li>Feedback provided is advisory in nature</li>
        <li>Final medical decisions remain the responsibility of the treating clinical doctor</li>
      </ul>
      <p>Consent confirmation is recorded for each submission.</p>

      <h2>4. Data Sharing and Disclosure</h2>
      <p>
        Medical and user data is accessible only to authorized Saveetha Hospital duty doctors and relevant administrators. Data is not sold, rented, or shared with third-party advertisers or external organizations. Data may be disclosed only if required by law or regulatory authorities.
      </p>

      <h2>5. Data Security</h2>
      <p>We implement appropriate technical and organizational security measures to protect data, including:</p>
      <ul>
        <li>Encrypted data transmission (HTTPS)</li>
        <li>Role-based access control</li>
        <li>Secure authentication mechanisms</li>
        <li>Restricted access to medical data</li>
      </ul>
      <p>Despite these measures, no digital system can guarantee absolute security.</p>

      <h2>6. Data Retention</h2>
      <p>
        Medical and user data is retained only for as long as necessary to fulfill clinical, legal, and operational requirements. Data may be archived in accordance with hospital policies and applicable laws.
      </p>

      <h2>7. Account Deletion and Data Removal</h2>
      <p>
        Users may request account deletion by contacting the app administrator at: <strong>nandakishorep2023.sse@saveetha.com</strong>. Upon verification, the account and associated personal data will be deleted or anonymized within 7 working days, except where retention is required by law or medical regulations.
      </p>

      <h2>8. Intended Audience</h2>
      <p>Saveetha Cardio is intended only for qualified healthcare professionals. The App is not designed for use by patients or the general public.</p>

      <h2>9. Children’s Privacy</h2>
      <p>Saveetha Cardio does not knowingly collect data from individuals under the age of 18. If such data is identified, it will be removed immediately.</p>

      <h2>10. User Rights</h2>
      <p>
        Users have the right to access, correct, or request deletion of their personal data, subject to applicable medical and legal obligations. Users may withdraw consent at any time; however, withdrawal does not affect processing already completed for clinical or legal purposes.
      </p>

      <h2>11. Changes to This Privacy Policy</h2>
      <p>We may update this Privacy Policy from time to time. Any changes will be reflected on this page with an updated effective date. Continued use of the App constitutes acceptance of the revised policy.</p>

      <h2>12. Contact Information</h2>
      <p>
        For questions or concerns regarding this Privacy Policy, please contact:
      </p>
      <ul>
        <li><strong>Saveetha Hospital</strong></li>
        <li>Email: <a href="mailto:nandakishorep2023.sse@saveetha.com">nandakishorep2023.sse@saveetha.com</a></li>
        <li>Location: Chennai, India</li>
      </ul>
    </div>
  );
}
