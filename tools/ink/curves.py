import pickle, numpy as np
for mode,k,t,m in pickle.load(open('/tmp/ink-curves.pkl','rb')):
    q=np.arange(0.1,0.85,0.04); print(["un temps","deux"][mode].ljust(9),k,' '.join(f"{x:4.1f}" for x in np.interp(q,t,m)))
