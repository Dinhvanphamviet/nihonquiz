export function JapaneseLearningIllustration() {
  return (
    <svg
      aria-hidden="true"
      viewBox="0 0 520 300"
      className="h-auto w-full"
      fill="none"
      xmlns="http://www.w3.org/2000/svg"
    >
      <ellipse cx="260" cy="277" rx="190" ry="14" fill="#E5DAD2" opacity=".65" />
      <circle cx="258" cy="150" r="128" fill="#EFE2DA" />

      <g transform="translate(55 58) rotate(-8 62 74)">
        <rect width="124" height="148" rx="16" fill="#FFFDF9" stroke="#C9BDB5" strokeWidth="2" />
        <rect x="13" y="13" width="98" height="25" rx="7" fill="#F1E6DF" />
        <text x="62" y="30" textAnchor="middle" fill="#A53A3D" fontSize="16" fontWeight="700">
          ひらがな
        </text>
        <text x="62" y="100" textAnchor="middle" fill="#34302D" fontSize="52" fontWeight="700">
          あ
        </text>
        <path d="M25 126h74" stroke="#D9D0C9" strokeWidth="6" strokeLinecap="round" />
      </g>

      <g transform="translate(165 105)">
        <path
          d="M0 22c34-17 68-17 102 0v139c-34-16-68-16-102 0V22Z"
          fill="#FFFDF9"
          stroke="#9F9188"
          strokeWidth="2"
        />
        <path
          d="M204 22c-34-17-68-17-102 0v139c34-16 68-16 102 0V22Z"
          fill="#FAF5EF"
          stroke="#9F9188"
          strokeWidth="2"
        />
        <path d="M102 22v139" stroke="#C9BDB5" strokeWidth="2" />
        <path
          d="M20 53h61M20 73h68M20 93h52"
          stroke="#D5CBC4"
          strokeWidth="6"
          strokeLinecap="round"
        />
        <path
          d="M123 53h61M123 73h54M123 93h68"
          stroke="#D5CBC4"
          strokeWidth="6"
          strokeLinecap="round"
        />
        <text x="51" y="132" textAnchor="middle" fill="#A53A3D" fontSize="28" fontWeight="700">
          日本語
        </text>
      </g>

      <g transform="translate(369 43) rotate(7 58 82)">
        <rect width="116" height="164" rx="15" fill="#FFFDF9" stroke="#C9BDB5" strokeWidth="2" />
        <rect x="14" y="14" width="52" height="20" rx="6" fill="#A53A3D" />
        <text x="40" y="28" textAnchor="middle" fill="white" fontSize="11" fontWeight="700">
          N5 QUIZ
        </text>
        {[55, 82, 109, 136].map((y, index) => (
          <g key={y}>
            <circle
              cx="27"
              cy={y}
              r="7"
              fill={index === 1 ? "#A53A3D" : "#F4EEE9"}
              stroke={index === 1 ? "#A53A3D" : "#C8BDB5"}
            />
            <path d={`M44 ${y}h51`} stroke="#D5CBC4" strokeWidth="6" strokeLinecap="round" />
          </g>
        ))}
      </g>

      <g transform="translate(88 189)">
        <path d="M8 41a41 41 0 0 1 82 0" stroke="#A53A3D" strokeWidth="12" strokeLinecap="round" />
        <rect y="38" width="19" height="47" rx="9" fill="#A53A3D" />
        <rect x="79" y="38" width="19" height="47" rx="9" fill="#A53A3D" />
        <path d="M88 78c0 16-11 22-28 22" stroke="#A53A3D" strokeWidth="5" strokeLinecap="round" />
        <circle cx="55" cy="100" r="5" fill="#A53A3D" />
      </g>

      <circle cx="42" cy="168" r="6" fill="#B96868" />
      <path d="M32 168h20M42 158v20" stroke="#B96868" strokeWidth="3" strokeLinecap="round" />
      <circle cx="486" cy="238" r="6" fill="#857B74" />
      <path d="M476 238h20M486 228v20" stroke="#857B74" strokeWidth="3" strokeLinecap="round" />
    </svg>
  );
}
